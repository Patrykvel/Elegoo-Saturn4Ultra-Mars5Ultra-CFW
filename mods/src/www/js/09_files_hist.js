// ---------- files on the printer (the web server's directory index) ----------
const PRINT_EXT = /\.(ctb|goo)$/i, LOCAL = {src: "local", dir: "/media/mmcblk0p3/", pre: "/local/"};
let files = [], filesT = 0, stores = [LOCAL];
const ICON = {
  print: '<svg viewBox="0 0 24 24" fill="currentColor"><path d="M8 5v14l11-7z"/></svg>',
  dl: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M12 4v11m0 0-4-4m4 4 4-4M5 20h14"/></svg>',
  del: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M4 7h16M10 11v6m4-6v6M6 7l1 13h10l1-13M9 7V4h6v3"/></svg>'};
const fmtSize = b => b >= 1048576 ? (b / 1048576).toFixed(1) + " MB" : Math.max(1, Math.round(b / 1024)) + " KB";
const dated = f => f.mtime >= 1577836800;      // older = the clock was not set
const fmtDate = t => t < 1577836800 ? "date unknown" : new Date(t * 1000).toLocaleString([], {day: "2-digit", month: "short", hour: "2-digit", minute: "2-digit", hour12: false, timeZone: "UTC"});
const thumbUrl = f => { const i = f.name.lastIndexOf("."), stem = i > 0 ? f.name.slice(0, i) : f.name;
  return THUMBS + encodeURIComponent(`${stem}_${f.name.slice(i + 1)}.bmp`) + `?m=${f.mtime}`; };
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
    // newest first. A file saved while the printer clock was unset has the FAT default date (1980): its date is
    // unknown, but the server lists a store in directory order (oldest first), so those files go first,
    // latest added on top, then the dated ones by time.
    files = all.sort((a, b) => (dated(a) !== dated(b)) ? (dated(a) ? 1 : -1) : dated(a) ? b.mtime - a.mtime : b.ord - a.ord);
    await loadSlow(); await loadProfiles(); loadResins(); renderFiles(); renderHistory();
  } catch (e) { $("finfo").textContent = "Could not read the file list: " + e.message; }
}

function renderFiles() {
  const now = printingName(), idle = status && curStatus() === 0;
  const total = files.reduce((a, f) => a + f.size, 0), usb = files.some(f => f.src === "usb");
  let info = `${files.length} file${files.length === 1 ? "" : "s"} · ${fmtSize(total)}` + (usb ? " · incl. USB stick" : "");
  if (attrs && attrs.RemainingMemory) info += ` · ${(attrs.RemainingMemory / 1073741824).toFixed(1)} GB free`;
  $("finfo").textContent = info;
  const sig = JSON.stringify([files, now, idle, SLF, PF.links, PF.list.map(p => p.name), pfOn()]);
  if (sig === renderFiles.sig) return;                 // only redraw on change (keeps clicks/thumbs)
  renderFiles.sig = sig;
  $("flist").innerHTML = files.length ? files.map((f, i) => {
    const isNow = now && now === f.name;
    return `<li class="${isNow ? "now" : ""}">
      <img class="th" loading="lazy" alt="" src="${thumbUrl(f)}" onerror="this.style.visibility='hidden'">
      <div><div class="fn" title="${esc(f.name)}">${esc(f.name)}${isNow ? '<span class="pill">printing</span>' : ""}</div>
        <div class="sub">${fmtSize(f.size)} · ${fmtDate(f.mtime)}${f.src === "usb" ? " · USB" : ""}</div>
        ${f.src === "local" ? (sl => `<button class="slb${sl ? " has" : ""}" data-act="slow" data-i="${i}">Slow layers${sl ? " · " + sl.nl : ""}</button>`)(SLF[stemOf(f.name)]) : ""}${(pn => pn ? `<span class="pfb">Profile · ${esc(pn)}</span>` : "")(pfOn() && profAll().some(p => p.name === PF.links[stemOf(f.name)]) ? PF.links[stemOf(f.name)] : "")}</div>
      <div class="fa">
        <button class="ib" data-act="print" data-i="${i}" title="Print" ${idle ? "" : "disabled"}>${ICON.print}</button>
        <a class="ib" href="${fileUrl(f)}" title="Download" download="${esc(f.name)}">${ICON.dl}</a>
        <button class="ib del" data-act="del" data-i="${i}" title="Delete" ${isNow ? "disabled" : ""}>${ICON.del}</button>
      </div></li>`;
  }).join("") : `<li class="empty">No print files on the printer.</li>`;
}

const prefix = f => stores.find(s => s.src === f.src).pre;
$("flist").addEventListener("click", async e => {
  const b = e.target.closest("button[data-act]"); if (!b) return;
  const f = files[+b.dataset.i];
  if (b.dataset.act === "slow") return slowOpen(stemOf(f.name));
  if (b.dataset.act === "del") {
    if (!await ask({title: "Delete file?", body: `<b>${esc(f.name)}</b> (${fmtSize(f.size)}) will be deleted from the printer. This cannot be undone.`,
                    ok: "Delete", danger: true})) return;
    try {
      const pi = status && status.PrintInfo;
      if (curStatus() === 1 && pi && pi.Filename && pi.Filename.split("/").pop() === f.name) throw new Error("that file is being printed");
      await sdcpAck(259, {FileList: [prefix(f) + f.name], FolderList: []}); toast(`Deleted ${f.name}`);
    } catch (err) { toast("Delete failed: " + err.message, true); }
    loadFiles();
  } else {
    const pfs = pfOn() ? profAll() : [], stem = stemOf(f.name), cur = PF.links[stem], has = pfs.some(p => p.name === cur);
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
        body: `<img class="dthumb" src="${thumbUrl(f)}" alt="" onerror="this.remove()"><b>${esc(f.name)}</b><br>The printer starts right away. Reminder:`,
        notes: ["Resin in the vat, enough for this print", "Build plate clean and mounted tight",
                "Vat clean, release film intact, lid closed"], ok: "Start print",
        init: pfs.length || RP.list.length ? () => {
          if (pfs.length) { $("dchecks").insertAdjacentHTML("beforeend", pick); $("pfsel").addEventListener("change", pfUpd); pfUpd(); }
          if (RP.list.length) {                                   // resin profile of this print (remembered per file in this browser)
            const lastR = localStorage.getItem("sgresinf_" + stem), act = rpAct(), sel = lastR !== null ? lastR : act;
            $("dchecks").insertAdjacentHTML("beforeend", `<div class="pfpick"><label class="label" for="rpdsel">Resin profile</label>
              <select id="rpdsel" class="dfield"><option value="">None: the exposure times of the file</option>` +
              RP.list.map(p => `<option value="${esc(p.name)}"${p.name === sel ? " selected" : ""}>${esc(p.name)}</option>`).join("") + `</select></div>`);
          }
        } : null})) return;
    const prof = pfs.length ? $("pfsel").value : "", rem = pfs.length && !$("pfremrow").hidden && $("pfrem").checked;
    const rsel = RP.list.length && $("rpdsel") ? $("rpdsel").value : null;
    try {
      if (curStatus() !== 0) throw new Error("the printer is not idle");
      if (prof) {                                          // the profile first; if it cannot be applied the print does not start
        try { await cmd(profCmd("restore", prof)); } catch (err) { throw new Error(`profile ${prof}: ${err.message}`); }
      }
      if (rsel !== null) {                                  // the resin profile first; if it cannot be applied the print does not start
        try { await cmd(rsel ? "resin " + rsel : "resin off"); localStorage.setItem("sgresinf_" + stem, rsel); } catch (err) { throw new Error(`resin profile ${rsel}: ${err.message}`); }
      }
      if (rem) { try { await helper("/api/fprof", stem + "\n" + prof); } catch (err) { toast("Profile link not saved: " + err.message, true); } }
      await sdcpAck(128, {Filename: prefix(f) + f.name, StartLayer: 0}); toast(`Print started: ${f.name}` + (prof ? ` · profile ${prof}` : ""));
      if (rem) loadProfiles();
    } catch (err) {
      if (/refused \(code /i.test(err.message) && typeof alertShow === "function") {
        alertShow([{key: -3, t: null, m: `Could not start ${f.name}: ${err.message}. Check the printer touchscreen — a confirmation dialog (e.g. Print Complete or warning) may need to be confirmed first.`, d: "", layer: -1}]);
      }
      toast("Start failed: " + err.message, true);
    }
  }
});
$("frefresh").addEventListener("click", loadFiles);

// ---------- slow layer lists (8.20): sglog/layertilt/<stem>.txt, written by sgwebd ----------
// Read through :3030 (directory index + files); saved with POST /api/slow "<stem>\n<text>".
// Same rules as sgwebd.tcl / sgtilt.c: layers 1-based, "20-35" / "120", commas, spaces or
// lines, "#" comments; ranges merged.
const SLDIR = SGLOG + "layertilt/";
let SLF = {};                                     // stem -> {text, nl, ranges}
const SLP = {stem: null, dirty: false};
const stemOf = n => { const i = n.lastIndexOf("."); return i > 0 ? n.slice(0, i) : n; };
function slowParse(text) {
  const rs = []; let ln = 0;
  for (let line of text.split("\n")) {
    ln++; const h = line.indexOf("#"); if (h >= 0) line = line.slice(0, h);
    for (const tok of line.split(/[\s,]+/)) {
      if (!tok) continue;
      const m = /^([1-9]\d{0,5})(?:-([1-9]\d{0,5}))?$/.exec(tok), a = m && +m[1], b = m && (m[2] ? +m[2] : a);
      if (!m || a > 100000 || b > 100000 || b < a) return {err: `line ${ln}: '${tok}' is not a layer or range` + (m && b < a ? " (reversed)" : "")};
      rs.push([a, b]);
    }
  }
  if (rs.length > 512) return {err: "more than 512 ranges"};
  const out = [];
  for (const r of rs.sort((x, y) => x[0] - y[0]))
    if (out.length && r[0] <= out[out.length - 1][1] + 1) out[out.length - 1][1] = Math.max(out[out.length - 1][1], r[1]);
    else out.push(r.slice());
  return {ranges: out, nl: out.reduce((n, r) => n + r[1] - r[0] + 1, 0)};
}
async function loadSlow() {
  const next = {};
  try {
    for (const f of await listDir(SLDIR)) {
      if (f.size < 0 || !/\.txt$/i.test(f.name)) continue;
      const r = await fetch(SLDIR + encodeURIComponent(f.name) + "?m=" + f.mtime, {cache: "no-store"});
      if (!r.ok) continue;
      const text = await r.text(), p = slowParse(text);
      next[f.name.slice(0, -4)] = {text, nl: p.err ? 0 : p.nl, ranges: p.ranges || []};
    }
  } catch (e) {}                                  // no folder yet: no lists
  SLF = next;
}
function slowCheck() {
  const p = slowParse($("sltext").value);
  $("slchips").innerHTML = p.err ? "" : p.ranges.map(r => `<span>${r[0] === r[1] ? r[0] : r[0] + "–" + r[1]}</span>`).join("");
  $("slchk").innerHTML = p.err ? `<span style="color: var(--bad)">${esc(p.err)} (nothing saved)</span>` :
    p.nl ? `<span class="ok-txt">✓ ${p.nl} slow layer${p.nl === 1 ? "" : "s"} in ${p.ranges.length} range${p.ranges.length === 1 ? "" : "s"}</span>` :
    "No layers listed: saving keeps an empty list (no slow layers)";
  $("slsave").disabled = !!p.err || !SLP.dirty;
  $("sldel").disabled = !SLF[SLP.stem];
  $("sldl").disabled = !$("sltext").value.trim();
}
function slowOpen(stem) {            // stem null = no print file yet: the card opens read-only (opened from the Features list)
  SLP.stem = stem; SLP.dirty = false;
  $("slname").textContent = stem || "no print file yet";
  $("sltext").value = stem && SLF[stem] ? SLF[stem].text : "";
  $("sltext").disabled = !stem; $("slup").disabled = !stem;
  document.querySelector('label[for="slup"]').style.opacity = stem ? "" : ".45";
  $("slowcard").hidden = false; slowCheck(); slbeepSync();
  if (!stem) $("slchk").textContent = "Pick a print file first: in the Files card use its Slow layers button to edit the list of that file.";
  $("slowcard").scrollIntoView({behavior: "smooth", block: "nearest"});
}
const slowClose = () => { $("slowcard").hidden = true; SLP.stem = null; };
// beep option (sgtilt.c "slowbeep 0|1|test"): shown only when the library has it (live.json slow.beep)
function slbeepSync() {
  const so = L && L.slow;
  $("slbrow").hidden = !(so && so.beep !== undefined);
  if (so && so.beep !== undefined) $("slbeep").checked = !!so.beep;
}
$("slbeep").addEventListener("change", async () => {
  const on = $("slbeep").checked;
  try { await cmd("slowbeep " + (on ? 1 : 0)); toast(on ? "Beep before slow ranges on" : "Beep before slow ranges off"); }
  catch (e) { $("slbeep").checked = !on; toast("Beep: " + e.message, true); }
});
$("slbtest").addEventListener("click", async () => {
  try { await cmd("slowbeep test"); } catch (e) { toast("Beep: " + e.message, true); }
});
$("sltext").addEventListener("input", () => { SLP.dirty = true; slowCheck(); });
$("slclose").addEventListener("click", slowClose);
$("slcancel").addEventListener("click", slowClose);
$("slup").addEventListener("change", async () => {
  const f = $("slup").files[0]; $("slup").value = ""; if (!f) return;
  if (f.size > 8000) return toast("Slow layers: the file is too big (max 8 KB)", true);
  $("sltext").value = (await f.text()).replace(/\r\n?/g, "\n"); SLP.dirty = true; slowCheck();
});
$("sldl").addEventListener("click", () => {
  const a = document.createElement("a");
  a.href = URL.createObjectURL(new Blob([$("sltext").value], {type: "text/plain"}));
  a.download = SLP.stem + ".txt"; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 1000);
});
$("slsave").addEventListener("click", async () => {
  try {
    const j = await helper("/api/slow", SLP.stem + "\n" + $("sltext").value);
    toast(`Slow layers saved for ${SLP.stem}: ${j.nl} layer${j.nl === 1 ? "" : "s"} (used from the next layer if printing)`);
    await loadSlow(); renderFiles(); slowClose();
  } catch (e) { toast("Slow layers: " + e.message, true); }
});
$("sldel").addEventListener("click", async () => {
  if (!await ask({title: "Delete the slow layers?", body: `The layer list of <b>${esc(SLP.stem)}</b> is deleted: that file prints with the normal tilt profile only.`, ok: "Delete", danger: true})) return;
  try { await helper("/api/slowdel", SLP.stem); toast(`Slow layers deleted for ${SLP.stem}`); await loadSlow(); renderFiles(); slowClose(); }
  catch (e) { toast("Slow layers: " + e.message, true); }
});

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
$("fup").addEventListener("change", async e => {
  const file = e.target.files[0]; e.target.value = "";
  if (!file) return;
  if (upl) return toast("Another upload is running", true);
  if (!PRINT_EXT.test(file.name) || /[\/\\]/.test(file.name) || file.name.startsWith("."))
    return toast("Only .ctb and .goo files can be uploaded", true);
  const useBig = file.size > BIG_UPLOAD;
  if (useBig && !AUTH.tok) { loginAsk(); return toast("Log in first to upload files larger than 2 GB", true); }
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
      toast(`Uploaded ${file.name} (${fmtSize(file.size)}), verified on the printer`);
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
});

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
function renderPrintCtl() {
  const cur = curStatus(), ps = status && status.PrintInfo ? status.PrintInfo.Status : null;
  $("pctl").hidden = cur !== 1;
  const paused = ps === 5 || ps === 6;
  $("ppause").textContent = paused ? "Resume" : "Pause";
  $("ppause").dataset.act = paused ? "resume" : "pause";
  if (cur !== lastCur) { if (lastCur !== null) loadFiles(); lastCur = cur; }   // print started / ended
  if (Date.now() - filesT > 30000) loadFiles(); else renderFiles();
}
$("ppause").addEventListener("click", async () => {
  const act = $("ppause").dataset.act;
  try {
    if (curStatus() !== 1) throw new Error("no print running");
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
const HNAME = /^(?:(\d{4})(\d{2})(\d{2})_(\d{2})(\d{2})(\d{2})|boot\d+)_(.+)\.csv$/;
// the job log name of a print file, as sglog.c makes it: every byte outside A-Z a-z 0-9 . - becomes "_" (no collapsing)
const hStem = n => Array.from(new TextEncoder().encode(n.replace(/\.[^.]+$/, "")), c => /[A-Za-z0-9.-]/.test(String.fromCharCode(c)) ? String.fromCharCode(c) : "_").join("");
const hDate = t => new Date(t * 1000).toLocaleString([], {day: "2-digit", month: "short", year: "numeric",
  hour: "2-digit", minute: "2-digit", hour12: false, timeZone: "UTC"});
const hRun = r => !!(L && L.job && L.job.active && L.job.csv === r.name);

async function loadHistory() {
  try {
    const dir = await listDir(SGLOG), all = dir.filter(f => f.size >= 0 && !f.name.endsWith(".peel.csv") && HNAME.test(f.name));
    const peelf = new Set(dir.filter(f => f.size > 0 && f.name.endsWith(".peel.csv")).map(f => f.name));
    const tlf = new Map(dir.filter(f => f.size > 0 && /\.h264$/.test(f.name)).map(f => [f.name, f.size]));
    const tld = new Map();                                   // timelapse files in the hidden folder on the files partition (name -> size)
    try { for (const f of await listDir(TLDIR)) if (f.size > 0 && /\.h264$/.test(f.name)) tld.set(f.name, f.size); } catch (e) { /* folder not there yet */ }
    const old = new Map(HIST.rows.map(r => [r.name, r]));
    HIST.rows = all.map(f => {
      const m = f.name.match(HNAME), prev = old.get(f.name);
      return {name: f.name, size: f.size, mtime: f.mtime, stem: m[7], peel: peelf.has(f.name.replace(/\.csv$/, ".peel.csv")), tl: tld.get(f.name.replace(/\.csv$/, ".h264")) || tlf.get(f.name.replace(/\.csv$/, ".h264")) || 0, tlhid: tld.has(f.name.replace(/\.csv$/, ".h264")), meta: prev && prev.size === f.size ? prev.meta : undefined,
        date: m[1] ? Date.UTC(+m[1], +m[2] - 1, +m[3], +m[4], +m[5], +m[6]) / 1000 : 0};
    }).sort((a, b) => (!!a.date !== !!b.date) ? (a.date ? 1 : -1) : a.date ? b.date - a.date : b.mtime - a.mtime);
    for (const n of [...HIST.sel]) if (!HIST.rows.some(r => r.name === n)) HIST.sel.delete(n);
    renderHistory();
    if (typeof telRefreshJobs === "function") telRefreshJobs();
  } catch (e) { $("hinfo").textContent = "Could not read the job logs: " + e.message; }
}

// layers + recording time from the last 3 KB of a log (explicit byte range: the server ignores "bytes=-N")
async function histMeta(r) {
  r.meta = null;
  try {
    const from = Math.max(0, r.size - 3000);
    const resp = await fetch(SGLOG + encodeURIComponent(r.name), {headers: {Range: `bytes=${from}-${r.size - 1}`}, cache: "no-store"});
    if (resp.status !== 206) return;
    const rows = (await resp.text()).split("\n").slice(1).map(l => l.split(",")).filter(c => c.length > 3 && c[2] !== "" && !isNaN(+c[2]));
    const last = rows[rows.length - 1];
    if (last) r.meta = {layers: +last[2] + 1, secs: Math.round(+last[1])};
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
      <div style="min-width: 0"><div class="fn" title="${esc(r.name)}">${esc(nm)}${run ? '<span class="pill">printing</span>' : ""}</div>
        <div class="sub">${bits.join(" · ")}</div></div>
      <div class="fa"><button type="button" class="ib" data-insp="${esc(r.name)}" title="Inspect full print telemetry &amp; algorithms in the Telemetry tab" aria-label="Inspect ${esc(nm)}">${ICON_TEL}</button>${r.tl ? `<a class="ib" href="${(r.tlhid ? TLDIR : SGLOG) + encodeURIComponent(r.name.replace(/\.csv$/, ".h264"))}" download="${esc(r.name.replace(/\.csv$/, ".h264"))}" title="Download the timelapse (${fmtSize(r.tl)}, H.264: make the video on your PC with ffmpeg -framerate 30 -i FILE.h264 -c copy FILE.mp4)" aria-label="Download the timelapse of ${esc(nm)}">${ICON_FILM}</a>` : ""}<a class="ib" href="${SGLOG + encodeURIComponent(r.name)}" download="${esc(r.name)}" title="${run ? "Download what is recorded so far" : "Download this log (CSV)"}">${ICON.dl}</a></div></li>`;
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
// the card opens with the Job history button of the Files card and closes with ×
function hOpen(open) {
  $("histcard").hidden = !open; $("hopen").setAttribute("aria-expanded", open);
  if (open) { loadHistory(); $("histcard").scrollIntoView({behavior: "smooth", block: "nearest"}); }
}
$("hopen").addEventListener("click", () => hOpen($("histcard").hidden));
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

