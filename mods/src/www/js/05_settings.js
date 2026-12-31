// ---------- settings: save / restore saved / restore defaults (sgwait.c "settings ...") ----------
const SET_DEF = {dw: 0, wh: 0, grad: 3.5, win: 1, min: 1, maxw: 45, we: [20, 7, 2, 45], db: 1, wt: 0, auto: 1, hp: 1, tpre: 30, tprint: 40,
  slow: [18, 18, 18, 18, 0, 0], ui: [50, 200],
  gs: [1, 1, 0], ov: 0, beep: 0, zo: 0, tcs: 0, sen: 1, jl: 1, dl: [0, 2000, 1500, 20, 5, 0],
  fan: [0, 60, 100, 30, 40, 40, 1], peel: [0, 45, 140, 30, 12, 35, 0, 1, 0], tauto: [0, 1, 0], vat: [1, 1, 0]};
// tilt [N, A..Y] in one line: release angle stage1/stage2 | after N, return the same (one stage: the speed)
const fmtTilt = t => { const rel = (a, s1, s2) => a > 0 ? `${a}° ${s1}/${s2}` : `${s2}`, ret = (a, s1, s2) => a > 0 ? `${a}° ${s1}/${s2}` : `${s1}`;
  return `N ${t[0]} · release ${rel(t[6], t[3], t[4])} | ${rel(t[12], t[9], t[10])} · return ${ret(t[5], t[1], t[2])} | ${ret(t[11], t[7], t[8])}`; };
const onoff = v => v ? "on" : "off";
function setGroups(x, mask) {
  const H = heat(), hasHeat = !!(H && H.has_heater) || x.hp === 0 || x.hp === 1;
  const hasMaxw = x.maxw !== undefined && (!mask || mask.maxw !== undefined);
  const hasWe = !!x.we && (!mask || !!mask.we);
  const hasDlAs = x.dl && x.dl[5] !== undefined && (!mask || (mask.dl && mask.dl[5] !== undefined));
  const hasPeelSnap = x.peel && x.peel[8] !== undefined && (!mask || (mask.peel && mask.peel[8] !== undefined));
  const mwTxt = hasMaxw ? `–${(+x.maxw).toFixed(0)} s` : "";
  const weTxt = hasWe && x.we[0] > 0 ? ` · L1–${x.we[0]} < ${(+x.we[1]).toFixed(1)} g` : "";
  const wtRows = [
    ["Dynamic wait", `${onoff(x.dw)}${x.db ? " (+bot)" : ""} · < ${(+x.grad).toFixed(2)} g / ${(+x.win).toFixed(1)} s · ${(+x.min).toFixed(1)}${mwTxt || " s min"}${weTxt}`],
    ["Auto-tare when idle", onoff(x.auto)]
  ];
  if (hasHeat) {
    wtRows.push(["Vat heating", x.hp === 0 || x.hp === 1 ? `${onoff(x.hp)} · ${x.tprint} °C (continuous off UV)` : "not available"]);
  }
  const tiltRows = [];
  if (x.tilt) tiltRows.push(["Tilt", fmtTilt(x.tilt)]);
  if (x.tcs !== undefined && x.tcs !== null) tiltRows.push(["Custom tilt speeds", onoff(x.tcs)]);
  if (x.dl) tiltRows.push(["Dynamic lift", `${onoff(x.dl[0])} · max ${x.dl[1]} g${hasDlAs ? ` · auto-slow ${onoff(x.dl[5])}` : ""}`]);
  if (x.peel) tiltRows.push(["Dynamic Tilt", `${onoff(x.peel[0])} · N ${x.peel[3]}L · min ${x.peel[1]}° · follow +${(+x.peel[4]).toFixed(0)}° · reb ${(+x.peel[5]).toFixed(0)}% · gate ${onoff(x.peel[7])}${hasPeelSnap ? ` · snap ${onoff(x.peel[8])}` : ""}`]);
  if (x.tauto) {
    const pN = ["Delicate", "Balanced", "Fast"][x.tauto[1]] || "Balanced";
    const sG = x.tauto[2] >= 80 ? `${x.tauto[2]} g/cm²` : `${[260, 400, 540][x.tauto[1]] || 400} g/cm²`;
    tiltRows.push(["Full Auto Tilt", x.tauto[0] ? `on · ${pN} (${sG})` : "off (Manual)"]);
  }
  const safeRows = [];
  if (x.vat) {
    safeRows.push(["Vat Debris Guard", onoff(x.vat[0])]);
    const dm = ["off", "alert", "auto-pause"][x.vat[1]] || onoff(x.vat[1]);
    safeRows.push(["Failed Print Guard", dm + (x.vat[2] ? " · buzzer" : "")]);
  }
  if (x.fan) safeRows.push(["Cooling Fan", x.fan[0] === 2 ? "auto (35→100%, 30–40 °C)" : x.fan[0] === 1 ? `manual · ${x.fan[1]}%` : "off (stock)"]);
  const sysRows = [];
  if (x.ui) sysRows.push(["UI loop sleep", `${x.ui[0]} ms idle · ${x.ui[1]} ms printing`]);
  if (x.jl !== undefined && x.jl !== null) sysRows.push(["Job logging", onoff(x.jl)]);
  if (hasHeat && x.zo !== undefined && x.zo !== null) sysRows.push(["Plate move", onoff(x.zo)]);
  return [
    {title: "Wait & Tare", rows: wtRows},
    {title: "Tilt & Lift", rows: tiltRows},
    {title: "Safety & Cooling", rows: safeRows},
    {title: "System", rows: sysRows, extra: [["Force calibration k", `${L.k} · Full backup only`, true]]}
  ].filter(g => g.rows.length || (g.extra && g.extra.length));
}
function setRows(x, mask) {
  return setGroups(x, mask).flatMap(g => g.rows);
}
function setRenderGrid(x, nowObj, onlyDiff) {
  const nowMap = nowObj ? new Map(setRows(nowObj, x).map(r => [r[0], r[1]])) : null;
  const groups = setGroups(x);
  return groups.map(g => {
    const items = [];
    for (const [k, v] of g.rows) {
      const cur = nowMap && nowMap.has(k) ? nowMap.get(k) : null;
      const isDiff = cur !== null && cur !== v;
      if (onlyDiff && !isDiff) continue;
      const valHtml = isDiff ? `${esc(v)}<span class="cur">now: ${esc(cur)}</span>` : esc(v);
      items.push(`<div class="set-kv${isDiff ? " diff" : ""}"><span class="k">${esc(k)}</span><span class="v">${valHtml}</span></div>`);
    }
    if (!onlyDiff && g.extra) {
      for (const [k, v] of g.extra)
        items.push(`<div class="set-kv dim"><span class="k">${esc(k)}</span><span class="v">${esc(v)}</span></div>`);
    }
    if (!items.length) return "";
    return `<div class="set-tile"><div class="set-tile-h">${esc(g.title)}</div>${items.join("")}</div>`;
  }).join("");
}
function setNow() {
  const W = wait(), H = heat();
  const U = L.sys && L.sys.ui;
  return W && {...W, auto: L.auto.on, hp: (H && H.has_heater) ? H.hp : 9, tpre: H ? H.tpre : 0, tprint: H ? H.tprint : 0, tilt: tiltNow(),
    we: W.en !== undefined ? [W.en, W.egrad, W.emin, W.emax] : null,
    slow: L.slow ? L.slow.set : null, ui: U && U.ok ? [U.idle, U.print] : null,
    gs: L.gsync ? [L.gsync.on, L.gsync.auto, L.gsync.off] : null, beep: L.slow && L.slow.beep !== undefined ? L.slow.beep : null,
    zo: H && H.zopt !== undefined ? H.zopt : null, tcs: L.tilt && L.tilt.cust !== undefined ? L.tilt.cust : null, sen: L.slow ? L.slow.en : null, jl: L.job ? L.job.log : null,
    dl: L.dl ? [L.dl.on, L.dl.lim, L.dl.low || 1500, 20, 6, L.dl.as ? 1 : 0, L.dl.suc !== 0 ? 1 : 0] : null,
    fan: L.fan && L.fan.ok ? [L.fan.en, L.fan.speed, 100, 30, 40, 40, L.fan.en === 2 ? 1 : 0] : null,
    peel: L.peel && L.peel.ok ? [L.peel.on, L.peel.min, 140, L.peel.bl, L.peel.win, L.peel.grad, 0, L.peel.vis ? 1 : 0, L.peel.snap ? 1 : 0] : null,
    tauto: L.tauto && L.tauto.ok ? [L.tauto.on, L.tauto.pre, L.tauto.st_set || 0] : null,
    vat: L.vat && L.vat.ok ? [L.vat.on, L.vat.det, L.vat.det_beep ? 1 : 0] : null};
}
const setList = x => "<ul>" + setRows(x).map(r => `<li>${r[0]}: <b>${r[1]}</b></li>`).join("") + "</ul>";

function setRender() {
  const W = wait(), now = setNow();
  if (W && W.pf) return profRender();
  $("plist").hidden = true; $("setinsphead").hidden = true; $("setsave").textContent = "Save settings"; $("setrestore").textContent = "Restore saved"; $("setrestore").hidden = false;
  for (const id of ["setsave", "setrestore", "setdef"]) $(id).disabled = !W;
  if (!W) { $("setinfo").textContent = "Not available (logger not running, or unknown app version)"; $("setsum").innerHTML = ""; return; }
  $("setinfo").innerHTML = W.snap ? `Saved on the printer: <b>${new Date(W.snap.t * 1000).toLocaleString([], {hour12: false, timeZone: "UTC"})}</b>` : "No settings saved on the printer yet";
  $("setrestore").disabled = !W.snap;
  const html = setRenderGrid(now, null, false);
  if ($("setsum").innerHTML !== html) $("setsum").innerHTML = html;
}

async function setDo(what, title, body, ok, danger, done) {
  if (!await ask({title, body, ok, danger})) return;
  try { await cmd("settings " + what); toast(done); } catch (e) { toast("Settings: " + e.message, true); }
}
// Card Hide/Show & persistence are handled globally in 10_cards_ux.js
$("setsave").addEventListener("click", () => {
  if (pfOn()) return profSaveAs();
  const W = wait();
  setDo("save", "Save settings?", "Saves these settings on the printer:" + setList(setNow()) +
    (W.snap ? `<p class="sub">Replaces the settings saved on ${new Date(W.snap.t * 1000).toLocaleString([], {hour12: false, timeZone: "UTC"})}.</p>` : ""),
    "Save settings", false, "Settings saved on the printer");
});
$("setrestore").addEventListener("click", () => {
  if (pfOn()) return profRestore();
  const W = wait(); if (!W.snap) return;
  setDo("restore", "Restore saved settings?", `This sets on the printer (saved ${new Date(W.snap.t * 1000).toLocaleString([], {hour12: false, timeZone: "UTC"})}):` +
    setList(W.snap) + `<p class="sub">The force calibration (k) is kept. Pre-heat now is not changed.</p>`,
    "Restore saved", false, "Saved settings restored");
});
$("setdef").addEventListener("click", () => {
  setDo("defaults", "Restore default settings?", "This sets on the printer:" + setList(SET_DEF) +
    `<p class="sub">The force calibration (k) and your saved settings are kept. Pre-heat now is not changed.</p>`,
    "Restore defaults", true, "Default settings restored");
});

// ---------- printer password: the root password; sgwebd asks for it on critical actions (take_auth / auth_check) ----------
const pwBox = (id, label, auto) => `<label class="sub" for="${id}" style="display: block; margin-top: 8px">${label}</label><input id="${id}" class="dfield" type="password" maxlength="64" autocomplete="${auto}" spellcheck="false">`;
const withAuth = (payload, pw) => payload + "\nauth:" + pw;             // a protected request body = payload + last line "auth:<password>"
const pwTake = id => { const v = $(id).value; $(id).value = ""; return v; };   // read once, then clear the field
const pwEnter = ids => ids.forEach(id => $(id).addEventListener("keydown", e => { if (e.key === "Enter") { e.preventDefault(); $("dok").click(); } }));   // Enter would press the first button = Cancel

$("pwchange").addEventListener("click", async () => {
  if ($("accdlg").open) $("accdlg").close();
  if (!AUTH.in && !await loginAsk()) return;
  if (!await ask({title: "Change printer password", ok: "Change password",
      body: `<div id="pwq"><div style="display: flex; justify-content: flex-end">${manualBtnHtml("login", "Password &amp; Security")}</div></div>` +
        pwBox("pwold", "Current password", "current-password") + pwBox("pwnew", "New password", "new-password") + pwBox("pwnew2", "New password again", "new-password") +
        `<div class="sub" style="margin-top: 6px">1 to 64 characters.</div><div class="derr" data-err></div>`,
      init: () => { $("pwold").focus(); pwEnter(["pwold", "pwnew", "pwnew2"]); },
      check: () => { const n = $("pwnew").value;
        return !$("pwold").value ? "Enter the current password" : !n || n.length > 64 ? "The new password needs 1 to 64 characters" :
          n !== $("pwnew2").value ? "The two new passwords differ" : ""; }})) { ["pwold", "pwnew", "pwnew2"].forEach(pwTake); return; }
  const old = pwTake("pwold"), nw = pwTake("pwnew"); pwTake("pwnew2");
  try { const j = await helper("/api/password", withAuth(nw, old)); if (j.loggedout) authOut(); toast("Printer password changed; log in again"); }
  catch (e) { toast("Password: " + e.message, true); }
});

$("stockrestore").addEventListener("click", async () => {
  if (!AUTH.in && !await loginAsk()) return;
  const b = $("stockrestore"), info = $("stockinfo");
  b.disabled = true; info.textContent = "Checking the stock image and printer state…";
  try {
    const r = await fetch(HELPER + "/api/stock/check", {cache: "no-store"});
    const j = await r.json();
    if (!r.ok || !j.ok) {
      if (j && j.gauge_block) {
        info.textContent = "Return to stock blocked: " + (j.error || "40 Hz gauge mode is active");
        const pend = !!j.gauge_pending;
        await ask({
          title: "Switch back to 5 Hz before restoring stock",
          ok: "OK",
          cancel: false,
          body: (pend
            ? `<p>The <b>Stock 5 Hz</b> force sensor firmware is already staged on the printer, but the sensor board is still running at <b>40 Hz</b> because the printer has not been power-cycled yet.</p>`
            : `<p><b>Force sensor 40 Hz mode is currently active</b> on this Saturn 4 Ultra 16K.</p>`) +
            `<p style="color:var(--warn)"><b>Elegoo's stock firmware cannot downgrade the force sensor board</b> — its bootloader only accepts a higher header version. If you flash stock firmware now, the board will stay stuck on 40 Hz.</p>` +
            `<p><b>How to return to stock safely:</b><br>` +
            (pend
              ? `1. Switch the printer <b>OFF</b> and back <b>ON</b> with its physical power switch so the sensor board flashes back to stock 5 Hz.<br>` +
                `2. Verify in <b>System → Diagnostics &amp; Services</b> that the force sensor reads <b>~5 Hz</b>.<br>` +
                `3. Click <b>Return to stock</b> again.`
              : `1. Open <b>System → Diagnostics &amp; Services</b> and turn <b>OFF</b> <b>Force sensor 40 Hz mode</b>.<br>` +
                `2. Perform a full physical <b>power cycle</b> (OFF / ON) and confirm the sensor is back at <b>~5 Hz</b>.<br>` +
                `3. Click <b>Return to stock</b> again.`) + `</p>`
        });
        return;
      }
      throw new Error(j.error || "stock image check failed");
    }
    info.textContent = `Stock ${j.version} verified (${j.md5}). No USB or internet needed.`;
    const flexOn = L && L.flex && L.flex.st === 1;
    const is16k = !!(L && L.heat && L.heat.has_heater);
    if (!await ask({title: "Return to stock firmware?", danger: true, ok: "Install stock and restart",
      body: `The verified <b>${esc(j.version)}</b> stock image will replace this modified firmware. The printer will stop the print app, restart, and flash Elegoo's full stock image from internal storage. The dashboard and its features will be removed.` +
        `<p style="color:var(--warn)"><b>Do not switch the printer off while the update bar is on its screen</b> (several minutes). Elegoo's full stock image also rewrites IPL and U-Boot (with U-Boot CRC checking disabled); a power loss during that write requires UART recovery.</p>` +
        `<p style="color:var(--warn)"><b>Manually restart printer after reboot.</b> When the automatic reboot finishes, turn the printer off and back on with its physical power switch. A soft reboot can cause a self-check error.</p>` +
        `<p class="sub"><b>What stays on separate storage partitions:</b> print files, CFW logs/backups (<code>/media/mmcblk0p2/sglog/</code> and <code>/media/mmcblk0p1/mg/</code>), and saved machine settings (<code>machine_param_ref.bin</code>, including any Machine Settings edits).</p>` +
        (is16k ? `<p class="sub"><b>16K force sensor note:</b> if 40 Hz mode was ever used, the STM32 gauge header version remains bumped (even after switching back to 5 Hz), so a future Elegoo gauge update with a lower version number may be skipped by the gauge bootloader.</p>` : "") +
        (flexOn ? `<p style="color:var(--warn)"><b>Flex Plate compensation is on.</b> Its Z settings will stay in the machine settings file after stock firmware returns. Keep the flex plate mounted until those values are reset for a standard plate.</p>` : "") +
        pwBox("dpw", "Printer password", "current-password") + `<div class="derr" data-err></div>`,
      init: () => pwEnter(["dpw"]),
      check: () => $("dpw").value ? "" : "Enter the printer password",
      checks: ["The printer is idle", "I want to remove the modified firmware", "I will not switch the printer off during the update", "Manually restart printer after reboot"].concat(flexOn ? ["I will keep the flex plate mounted until its Z settings are reset"] : [])})) { pwTake("dpw"); return; }
    const pw = pwTake("dpw");
    await helper("/api/stock/restore", withAuth("RESTORE STOCK " + j.version, pw));
    info.textContent = "Stock update armed. The printer is restarting…";
    toast("Stock update armed; printer restarting");
  } catch (e) { info.textContent = "Return to stock unavailable: " + e.message; toast(info.textContent, true); }
  finally { b.disabled = false; }
});

// ---------- WebGUI CFW updater (cfw_update_*.tar.gz -> sgwebd /api/cfw/*) ----------
function bufToB64(ab) {
  const bytes = new Uint8Array(ab);
  let bin = "";
  for (let i = 0; i < bytes.length; i += 0x8000)
    bin += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
  return btoa(bin);
}
async function cfwLoadInfo() {
  try {
    const r = await fetch(HELPER + "/api/cfw/info", {cache: "no-store"});
    const j = await r.json();
    if (r.ok && j.ok && j.target) {
      $("cfwinfo").textContent = `Target: ${j.target} (${j.stock_version}, board ${j.board}). Upload cfw_update_${j.target}_v*.tar.gz — checks target, board, Ed25519 signature & checksums; keeps your password and settings.`;
    }
  } catch (e) {}
}
$("cfwup").addEventListener("click", async () => {
  if (!AUTH.in && !await loginAsk()) return;
  $("cfwfile").value = "";
  $("cfwfile").click();
});
if ($("wwwupddlg")) {
  $("wwwupddlg").addEventListener("cancel", e => {
    if ($("wwwupddlg").dataset.busy === "1") e.preventDefault();
  });
}
function cfwProgressModal(title, msg, sub, busy) {
  const dlg = $("wwwupddlg"), t = $("wwwupdtitle"), b = $("wwwupdbody"), ok = $("wwwupdok");
  if (!dlg || !t || !b) return;
  if (busy) dlg.dataset.busy = "1"; else delete dlg.dataset.busy;
  t.textContent = title;
  b.innerHTML = `<div class="updprog">${busy ? '<span class="updspin" aria-hidden="true"></span>' : ""}<div><b>${esc(msg)}</b></div></div>`
    + (sub ? `<p class="sub">${esc(sub)}</p>` : "");
  if (ok) { ok.hidden = !!busy; ok.textContent = busy ? "OK" : "Close"; }
  if (!dlg.open) dlg.showModal();
}
function cfwCloseProgressModal() {
  const dlg = $("wwwupddlg"), ok = $("wwwupdok");
  if (!dlg) return;
  delete dlg.dataset.busy;
  if (ok) { ok.hidden = false; ok.textContent = "OK"; }
  if (dlg.open) dlg.close();
}
async function cfwStageAndApply(ab, fileName, onStatus) {
  const b = $("cfwup"), info = $("cfwinfo");
  b.disabled = true;
  const msg0 = `Uploading & verifying ${fileName} (${(ab.byteLength / 1024).toFixed(0)} KB)…`;
  info.textContent = msg0;
  if (onStatus) onStatus(msg0, false);
  else cfwProgressModal("Uploading OrbitOS Update…", msg0, "Verifying target, board & MD5 checksums on the printer…", true);
  let staged = false, applying = false;
  try {
    const b64 = bufToB64(ab);
    const st = await helper("/api/cfw/stage", b64);
    staged = true;
    info.textContent = `Verified ${st.build} for ${st.target} (${st.changed} of ${st.total} files changed).`;
    if (onStatus) onStatus(null, false);
    else cfwCloseProgressModal();
    const fileList = st.files && st.files.length
      ? `<div class="sub" style="margin-top:8px;max-height:110px;overflow:auto;font-family:monospace">${st.files.map(esc).join("<br>")}</div>`
      : `<p class="sub">All ${st.total} files already match what is installed on the printer.</p>`;
    const warnPc = st.need_power_cycle
      ? `<p style="color:var(--warn)"><b>Power cycle required after update.</b> Native components (<code>libsgtap.so</code> / boot scripts) will be updated — switch the printer off and back on with its physical power switch after installing.</p>`
      : st.need_sgwebd_restart
      ? `<p class="sub">The helper service (<code>sgwebd</code>) will restart automatically (~10 s) after installing.</p>`
      : `<p class="sub">Only web dashboard files changed — takes effect right away after reloading the page.</p>`;
    if (!await ask({title: "Install OrbitOS update?", ok: st.changed ? "Install update" : "Re-verify & finish",
      body: `<b>Target verified:</b> ${esc(st.label)} (<code>${esc(st.target)}</code> · <code>${esc(st.board)}</code> · ${esc(st.stock_version)})<br>` +
        `<b>Build:</b> <code>${esc(st.build)}</code>${st.date ? ` · ${esc(st.date)}` : ""}<br>` +
        `<b>Files to update:</b> ${st.changed} / ${st.total} (MD5 verified · password &amp; settings kept · automatic backup created)` +
        fileList + warnPc +
        pwBox("dpw", "Printer password", "current-password") + `<div class="derr" data-err></div>`,
      init: () => pwEnter(["dpw"]),
      check: () => $("dpw").value ? "" : "Enter the printer password"})) {
      pwTake("dpw");
      try { await helper("/api/cfw/clear", ""); } catch (e) {}
      cfwLoadInfo();
      return;
    }
    const pw = pwTake("dpw");
    applying = true;
    info.textContent = `Installing ${st.build}…`;
    cfwProgressModal(
      "Installing OrbitOS Update…",
      `Installing ${st.build} (${st.changed} ${st.changed === 1 ? "file" : "files"})…`,
      "Writing verified files to the printer. Do not power off the printer — the dashboard will reload automatically.",
      true
    );
    const res = await helper("/api/cfw/apply", withAuth("APPLY CFW " + st.build, pw));
    staged = false;
    if (res.need_power_cycle) cfwSetReboot(res.build);
    const notice = res.need_power_cycle ? " Switch the printer OFF and back ON using the physical switch." : "";
    info.textContent = `Updated to ${res.build} (${res.applied} files; backup ${res.backup}).` + notice;
    toast("OrbitOS updated." + notice);
    if (res.need_sgwebd_restart) {
      // The old helper exits after 400 ms. Its replacement unpacks the dashboard before listening.
      const t0 = Date.now(), deadline = t0 + 30000;
      let ready = false;
      while (!ready && Date.now() < deadline) {
        const sec = Math.max(1, Math.round((Date.now() - t0) / 1000));
        cfwProgressModal(
          "Installing OrbitOS Update…",
          `Restarting dashboard service (${sec}s)…`,
          "Waiting for the printer helper service to come back online. The page will reload automatically.",
          true
        );
        await new Promise(resolve => setTimeout(resolve, 1500));
        try {
          const j = await cfwFetchJson(HELPER + "/api/cfw/info", 2500);
          ready = j.ok && j.target === st.target && j.build === res.build;
        } catch (e) { /* watchdog restarts sgwebd after 10 s */ }
      }
      if (!ready) {
        info.textContent += " Dashboard service unavailable. Refresh when it reconnects.";
        cfwProgressModal(
          "Update Installed — Reconnecting Timed Out",
          `Installed ${res.build} (${res.applied} files).`,
          "The helper service took longer than expected to restart. Refresh this page once the printer reconnects." + notice,
          false
        );
        return;
      }
    }
    cfwProgressModal(
      "Installing OrbitOS Update…",
      `Updated to ${res.build || st.build} — reloading dashboard…`,
      "Loading the new dashboard version now.",
      true
    );
    let newV = "";
    try {
      const pj = await cfwFetchJson(HELPER + "/api/ping", 2000);
      if (pj && pj.www) newV = String(pj.www);
    } catch (e) {}
    try {
      sessionStorage.setItem("sgWwwUpdated", JSON.stringify({
        build: res.build || st.build || "",
        applied: res.applied || 0,
        reboot: !!res.need_power_cycle,
        gaugeAuto40: !!res.gauge_auto40
      }));
      if (newV) sessionStorage.setItem("sgWwwReload", newV);
    } catch (e) {}
    if (newV) {
      const u = new URL(location.href);
      u.searchParams.set("v", newV);
      if (u.toString() !== location.href) location.replace(u.toString());
      else location.reload();
    } else {
      location.reload();
    }
  } catch (e) {
    if (staged) { try { await helper("/api/cfw/clear", ""); } catch (e2) {} }
    info.textContent = "OrbitOS update failed: " + e.message;
    if (applying || !onStatus) {
      cfwProgressModal("OrbitOS Update Failed", e.message, "No partial changes were applied. You can close this dialog and try again.", false);
    } else if (onStatus) {
      onStatus("OrbitOS update failed: " + e.message, true);
    }
    toast("OrbitOS update: " + e.message, true);
  } finally { b.disabled = false; }
}
$("cfwfile").addEventListener("change", async () => {
  const f = $("cfwfile").files && $("cfwfile").files[0];
  $("cfwfile").value = "";
  if (!f) return;
  if (/\.bin$/i.test(f.name)) {
    toast("Pick cfw_update_*.tar.gz for WebGUI updates (full ChituUpgrade.bin images are flashed via USB)", true);
    return;
  }
  if (f.size > 3 * 1024 * 1024) {
    toast("Update package too large (max 3 MB; select cfw_update_*.tar.gz)", true);
    return;
  }
  await cfwStageAndApply(await f.arrayBuffer(), f.name);
});

// ---------- CFW Online Update Checker (GitHub Pages mirror + GitHub API fallback) ----------
const CFW_REPO = "Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW";
const CFW_PAGES_MANIFEST = "https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/updates/latest.json";
const CFW_GH_LATEST = "https://api.github.com/repos/" + CFW_REPO + "/releases/latest";
const K_UPD_AUTO = "sgCfwUpdAuto", K_UPD_CACHE = "sgCfwUpdCache", K_UPD_SKIP = "sgCfwUpdSkip", K_UPD_REBOOT = "sgCfwReboot";
const UPD_TTL_MS = 5 * 60 * 1000;
let cfwLatestRel = null, cfwDownloading = false;

function cfwGetReboot() {
  try {
    const rb = JSON.parse(localStorage.getItem(K_UPD_REBOOT) || "null");
    if (!rb || !rb.build) return null;
    const curBoot = (L && L.boot) || "";
    const curSeq = (L && L.seq) || lastSeq || 0;
    if (curBoot) {
      if (rb.boot === null) {
        rb.boot = curBoot;
        try { localStorage.setItem(K_UPD_REBOOT, JSON.stringify(rb)); } catch (e) {}
        return rb;
      }
      if (curBoot !== rb.boot) {
        localStorage.removeItem(K_UPD_REBOOT);
        return null;
      }
      return rb;
    }
    if (rb.seq && curSeq && curSeq < rb.seq) {
      localStorage.removeItem(K_UPD_REBOOT);
      return null;
    }
    return rb;
  } catch (e) { return null; }
}
function cfwSetReboot(build) {
  const curSeq = (L && L.seq) || lastSeq || 0;
  const curBoot = (L && L.boot) || null;
  try { localStorage.setItem(K_UPD_REBOOT, JSON.stringify({build: build || "new CFW", seq: curSeq, boot: curBoot})); } catch (e) {}
  cfwShowBadge(cfwLatestRel);
}
function cfwSyncReboot(build) {
  if (build) {
    const cur = cfwGetReboot();
    if (!cur || cur.build !== build) cfwSetReboot(build);
  } else if (localStorage.getItem(K_UPD_REBOOT)) {
    localStorage.removeItem(K_UPD_REBOOT);
    cfwShowBadge(cfwLatestRel);
  }
}

function cfwParseVer(s) {
  const m = String(s || "").match(/(\d+(?:\.\d+)+)/);
  return m ? m[1].split(".").map(Number) : [];
}
function cfwCmpVer(a, b) {
  const pa = cfwParseVer(a), pb = cfwParseVer(b);
  const n = Math.max(pa.length, pb.length);
  for (let i = 0; i < n; i++) {
    const d = (pa[i] || 0) - (pb[i] || 0);
    if (d !== 0) return d;
  }
  return 0;
}
function cfwIsPrinting() {
  const cs = typeof curStatus === "function" ? curStatus() : null;
  const H = typeof heat === "function" ? heat() : null;
  return cs === 1 || cs === 2 || !!(H && H.printing);
}
async function cfwFetchJson(url, ms = 8000) {
  const ac = new AbortController();
  const t = setTimeout(() => ac.abort(), ms);
  try {
    const r = await fetch(url, {cache: "no-store", signal: ac.signal});
    if (!r.ok) throw new Error("HTTP " + r.status);
    return await r.json();
  } finally { clearTimeout(t); }
}
async function cfwFetchLatest() {
  try {
    const m = await cfwFetchJson(CFW_PAGES_MANIFEST, 7000);
    if (m && m.version && m.assets) return Object.assign({source: "pages"}, m);
  } catch (e) {}
  const rel = await cfwFetchJson(CFW_GH_LATEST, 8000);
  const assets = {};
  for (const a of (rel.assets || [])) {
    const m = String(a.name || "").match(/^cfw_update_([A-Za-z0-9_]+?)(?:_v[0-9][0-9A-Za-z._-]*)?\.tar\.gz$/);
    if (!m) continue;
    assets[m[1]] = {file: a.name, size: a.size || 0, md5: "", url: "", github_url: a.browser_download_url || ""};
  }
  const tag = rel.tag_name || "";
  const vm = tag.match(/(\d+(?:\.\d+)+)/);
  return {
    source: "github",
    version: vm ? vm[1] : tag.replace(/^[vV]/, ""),
    tag,
    name: rel.name || tag,
    published_at: rel.published_at || "",
    html_url: rel.html_url || ("https://github.com/" + CFW_REPO + "/releases"),
    notes: String(rel.body || "").slice(0, 3000),
    assets
  };
}
function cfwShowBadge(rel) {
  const badge = $("updbadge"), lbl = $("updbadgelbl");
  if (!badge) return;
  const dot = badge.querySelector(".dot");
  const rb = cfwGetReboot();
  if (rb) {
    badge.classList.add("reboot");
    if (dot) dot.className = "dot bad";
    lbl.textContent = "RESTART PRINTER";
    badge.hidden = false;
    return;
  }
  badge.classList.remove("reboot");
  if (dot) dot.className = "dot ok";
  const cur = window.SG_VERSION || "";
  const skip = localStorage.getItem(K_UPD_SKIP) || "";
  const newer = !!(rel && rel.version && cur && cfwCmpVer(rel.version, cur) > 0);
  if (newer && rel.tag !== skip) {
    lbl.textContent = "Update v" + rel.version;
    badge.hidden = false;
  } else {
    badge.hidden = true;
  }
}
function cfwOpenUpdateDialog(rel) {
  if (!rel) return;
  const cur = window.SG_VERSION || "current";
  const tid = (window.SG_TARGET && window.SG_TARGET.tid) || "";
  const asset = (rel.assets && tid && rel.assets[tid]) || null;
  const printing = cfwIsPrinting();
  $("updtitle").textContent = `OrbitOS Update Available (${cur} → v${rel.version})`;
  const sizeTxt = asset && asset.size ? ` (${(asset.size / 1024).toFixed(0)} KB)` : "";
  const dateTxt = rel.published_at ? ` · ${rel.published_at.slice(0, 10)}` : "";
  $("updmeta").innerHTML =
    `<b>Release:</b> ${esc(rel.name || rel.tag)}${esc(dateTxt)}<br>` +
    `<b>Target:</b> <code>${esc(tid || "unknown")}</code>` +
    (asset ? ` · <code>${esc(asset.file)}</code>${esc(sizeTxt)}` : ` · <span style="color:var(--warn)">no WebGUI bundle found for this target</span>`);
  const notesEl = $("updnotes");
  if (rel.notes && rel.notes.trim()) {
    notesEl.textContent = rel.notes.trim();
    notesEl.hidden = false;
  } else {
    notesEl.hidden = true;
  }
  const links = [];
  if (rel.html_url) links.push(`<a href="${esc(rel.html_url)}" target="_blank" rel="noopener">Open GitHub Release ↗</a>`);
  if (asset && (asset.github_url || asset.url)) {
    links.push(`<a href="${esc(asset.github_url || asset.url)}" target="_blank" rel="noopener" download>Download ${esc(asset.file)} manually</a>`);
  }
  $("updlinks").innerHTML = links.join("");
  const goBtn = $("updgo"), stat = $("updstat");
  stat.style.color = "";
  $("updskip").textContent = "Skip v" + rel.version;
  goBtn.disabled = false;
  if (printing) {
    goBtn.disabled = true;
    stat.textContent = "Printer is currently printing — wait until idle before installing an update.";
  } else if (!asset) {
    goBtn.disabled = true;
    stat.textContent = "No matching cfw_update_" + tid + "_v*.tar.gz package in this release.";
  } else if (!asset.url && !asset.pages_url) {
    goBtn.disabled = true;
    stat.textContent = "Auto-download mirror is not published yet for this release — download the file manually above and use Upload… in System.";
  } else {
    stat.textContent = "Downloads the verified package in your browser and installs it over Wi-Fi (keeps password & settings).";
  }
  if (!$("upddlg").open) $("upddlg").showModal();
}
async function cfwCheckUpdates(force = false) {
  const autoOn = localStorage.getItem(K_UPD_AUTO) !== "0";
  if (!force && !autoOn) { cfwShowBadge(null); return; }
  const cur = window.SG_VERSION || "";
  if (!cur) return;
  const chkBtn = $("cfwchk");
  if (force && chkBtn) { chkBtn.disabled = true; chkBtn.textContent = "Checking…"; }
  try {
    let rel = null;
    if (!force) {
      try {
        const c = JSON.parse(localStorage.getItem(K_UPD_CACHE) || "null");
        if (c && c.ts && (Date.now() - c.ts) < UPD_TTL_MS && c.rel) rel = c.rel;
      } catch (e) {}
    }
    if (!rel) {
      rel = await cfwFetchLatest();
      try { localStorage.setItem(K_UPD_CACHE, JSON.stringify({ts: Date.now(), rel})); } catch (e) {}
    }
    cfwLatestRel = rel;
    cfwShowBadge(rel);
    if (force) {
      if (cfwCmpVer(rel.version, cur) > 0) {
        cfwOpenUpdateDialog(rel);
      } else {
        toast(`CFW is up to date (${cur})`);
        $("cfwinfo").textContent = `Up to date (${cur}, latest release: v${rel.version}).`;
      }
    }
  } catch (e) {
    if (force) toast("Could not check GitHub for updates (offline?)", true);
  } finally {
    if (force && chkBtn) { chkBtn.disabled = false; chkBtn.textContent = "Check updates"; }
  }
}
window.cfwAutoCheck = () => cfwCheckUpdates(false);
document.addEventListener("visibilitychange", () => { if (!document.hidden) cfwCheckUpdates(false); });
if ($("cfwautosw")) {
  $("cfwautosw").checked = localStorage.getItem(K_UPD_AUTO) !== "0";
  $("cfwautosw").addEventListener("change", e => {
    localStorage.setItem(K_UPD_AUTO, e.target.checked ? "1" : "0");
    if (e.target.checked) cfwCheckUpdates(false);
    else cfwShowBadge(null);
  });
}
if ($("numfmt")) {
  const nfRender = () => { for (const b of $("numfmt").querySelectorAll("button")) {
    const on = b.dataset.nf === NF.sep; b.classList.toggle("on", on); b.setAttribute("aria-pressed", on ? "true" : "false"); } };
  $("numfmt").addEventListener("click", e => {
    const b = e.target.closest("button[data-nf]"); if (!b) return;
    NF.sep = b.dataset.nf;
    try { localStorage.setItem("sgNumFmt", NF.sep); } catch (err) {}
    nfRender();
    try { drawChart(); } catch (err) {}      // texts follow with the next poll, the canvas is redrawn here
  });
  nfRender();
}
if ($("cfwchk")) $("cfwchk").addEventListener("click", () => cfwCheckUpdates(true));
if ($("updbadge")) $("updbadge").addEventListener("click", () => {
  const rb = cfwGetReboot();
  if (rb) {
    ask({title: "Power cycle required", ok: "OK", cancel: false,
      body: `<b>Installed build:</b> <code>${esc(rb.build)}</code><p style="color:var(--warn)">Switch the printer <b>OFF</b> and back <b>ON</b> using its physical power switch so the updated native components load cleanly.</p><p class="sub">This notice disappears automatically once the printer restarts.</p>`});
    return;
  }
  cfwOpenUpdateDialog(cfwLatestRel);
});
setInterval(() => { if (localStorage.getItem(K_UPD_REBOOT) && !cfwGetReboot()) cfwShowBadge(cfwLatestRel); }, 2000);
cfwShowBadge(cfwLatestRel);
if ($("upddlg")) {
  $("upddlg").addEventListener("click", e => { if (e.target === $("upddlg") && !cfwDownloading) $("upddlg").close(); });
}
if ($("updskip")) {
  $("updskip").addEventListener("click", () => {
    if (cfwLatestRel && cfwLatestRel.tag) localStorage.setItem(K_UPD_SKIP, cfwLatestRel.tag);
    cfwShowBadge(null);
    $("upddlg").close();
    toast("Update notification hidden until a newer version is released");
  });
}
if ($("updgo")) {
  $("updgo").addEventListener("click", async () => {
    const rel = cfwLatestRel;
    const tid = (window.SG_TARGET && window.SG_TARGET.tid) || "";
    const asset = rel && rel.assets && tid ? rel.assets[tid] : null;
    if (!asset || (!asset.url && !asset.pages_url) || cfwDownloading) return;
    if (cfwIsPrinting()) { toast("Wait until the printer is idle before updating", true); return; }
    if (!AUTH.in) {
      $("upddlg").close();
      if (!await loginAsk()) return;
      if (!$("upddlg").open) $("upddlg").showModal();
    }
    const goBtn = $("updgo"), stat = $("updstat");
    cfwDownloading = true;
    goBtn.disabled = true;
    stat.textContent = `Downloading ${asset.file}…`;
    const urls = [asset.url, asset.pages_url].filter((u, i, a) => u && a.indexOf(u) === i);
    try {
      let ab = null, lastErr = null;
      for (const u of urls) {
        try {
          const r = await fetch(u, {cache: "no-store"});
          if (!r.ok) throw new Error("HTTP " + r.status);
          const total = +(r.headers.get("content-length") || asset.size || 0);
          let buf;
          if (r.body && r.body.getReader) {
            const reader = r.body.getReader(), chunks = [];
            let got = 0;
            while (true) {
              const {done, value} = await reader.read();
              if (done) break;
              chunks.push(value);
              got += value.byteLength;
              stat.textContent = total
                ? `Downloading ${asset.file}… ${Math.min(100, Math.round(got * 100 / total))}% (${(got / 1024).toFixed(0)} / ${(total / 1024).toFixed(0)} KB)`
                : `Downloading ${asset.file}… ${(got / 1024).toFixed(0)} KB`;
            }
            const out = new Uint8Array(got);
            let off = 0;
            for (const c of chunks) { out.set(c, off); off += c.byteLength; }
            buf = out.buffer;
          } else {
            buf = await r.arrayBuffer();
          }
          if (buf.byteLength < 64 || buf.byteLength > 3 * 1024 * 1024) {
            throw new Error("unexpected package size (" + buf.byteLength + " B)");
          }
          ab = buf;
          break;
        } catch (e) {
          lastErr = e;
        }
      }
      if (!ab) throw lastErr || new Error("download failed");
      stat.style.color = "";
      await cfwStageAndApply(ab, asset.file, (msg, isErr) => {
        if (msg === null) {
          if ($("upddlg").open) $("upddlg").close();
        } else {
          stat.style.color = isErr ? "var(--errtxt)" : "";
          stat.textContent = msg;
          if (isErr) goBtn.disabled = false;
        }
      });
    } catch (e) {
      stat.style.color = "var(--errtxt)";
      stat.textContent = "Auto-download failed (" + e.message + "). Use the manual download link above and Upload… in System.";
      toast("Download failed: " + e.message, true);
      goBtn.disabled = false;
    } finally {
      cfwDownloading = false;
    }
  });
}
if (window.SG_VERSION) cfwCheckUpdates(false);

// ---------- Developer: Telnet (port 23) opt-in toggle ----------
const TEL = {busy: false, avail: false, on: false};
async function telnetPoll() {
  if (TEL.busy) return;
  try {
    const r = await fetch(HELPER + "/api/telnet", {cache: "no-store"});
    if (!r.ok) { $("telsw").disabled = true; return; }
    const j = await r.json();
    TEL.avail = true; TEL.on = !!j.on;
    const sw = $("telsw");
    sw.disabled = false;
    if (document.activeElement !== sw) sw.checked = TEL.on;
    $("telsub").textContent = TEL.on
      ? (j.boot ? "Running on port 23 (enabled at boot · uses the printer password)" : "Running on port 23 (this boot only)")
      : "Off (default · root shell over LAN on port 23)";
  } catch (e) { $("telsw").disabled = true; }
}
$("telsw").addEventListener("click", async e => {
  e.preventDefault();
  if (TEL.busy || !TEL.avail) return;
  if (!AUTH.in && !await loginAsk()) return;
  const want = TEL.on ? 0 : 1;
  if (want === 1) {
    const ok = await ask({
      title: "Enable root Telnet on port 23?",
      body: "Telnet opens an unencrypted root shell over your local LAN (port 23) using your dashboard password and <b>persists across reboots</b> until you turn it off.",
      notes: ["Keep Telnet disabled unless you are actively debugging or deploying over LAN."],
      ok: "Enable Telnet",
      danger: true,
    });
    if (!ok) return;
  }
  TEL.busy = true; $("telsw").disabled = true;
  try {
    const j = await helper("/api/telnet", String(want));
    TEL.on = !!j.on;
    $("telsw").checked = TEL.on;
    $("telsub").textContent = TEL.on
      ? "Running on port 23 (enabled at boot · uses the printer password)"
      : "Off (default · root shell over LAN on port 23)";
    toast(TEL.on ? "Telnet enabled on port 23" : "Telnet disabled");
  } catch (err) { toast("Telnet: " + err.message, true); }
  finally { TEL.busy = false; $("telsw").disabled = false; }
});

// ---------- Developer: SSH (port 22) opt-in toggle (off by default; hidden in SSH=0 images) ----------
const SSHD = {busy: false, avail: null, on: false, keys: 0};
const SSHKEY = /^ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAI[A-Za-z0-9+/]{43}( [A-Za-z0-9@._ -]*)?$/;
function sshRender(j) {
  SSHD.avail = !!j.avail; SSHD.on = !!j.on; SSHD.keys = j.keys || 0;
  $("sshrow").hidden = !SSHD.avail;
  const sw = $("sshsw");
  if (document.activeElement !== sw) sw.checked = SSHD.on;
  $("sshsub").textContent = SSHD.on ? `Running on port 22 (enabled at boot · ${SSHD.keys} key${SSHD.keys === 1 ? "" : "s"} · no password login)`
    : j.boot ? "Enabled, but not running (see /tmp/mod_hook.log)" : "Off (default · root shell over LAN with your own SSH key)";
}
async function sshPoll() {
  if (SSHD.busy || SSHD.avail === false) return;
  try {
    const r = await fetch(HELPER + "/api/ssh", {cache: "no-store"});
    if (r.ok) sshRender(await r.json());
  } catch (e) {}
}
$("sshsw").addEventListener("click", async e => {
  e.preventDefault();
  if (SSHD.busy) return;
  if (!AUTH.in && !await loginAsk()) return;
  let body = "0";
  if (!SSHD.on) {
    const val = () => $("sshkey").value.trim();
    let key = "";
    const ok = await ask({
      title: "Enable root SSH on port 22?",
      body: `SSH opens an encrypted root shell over your local LAN and <b>persists across reboots</b> until you turn it off. Only the key you enter here can log in.
        <label class="sub" for="sshkey" style="display: block; margin-top: 8px">Your public key (content of <code>id_ed25519.pub</code>)</label><input id="sshkey" class="dfield" type="text" autocomplete="off" spellcheck="false" placeholder="ssh-ed25519 AAAA… you@your-computer">
        <div class="sub" style="margin-top: 6px">${SSHD.keys ? `Leave empty to keep the ${SSHD.keys} saved key${SSHD.keys === 1 ? "" : "s"}; a new key replaces them.` : "No key yet? Run <code>ssh-keygen -t ed25519</code> on your computer."}</div><div class="derr" data-err></div>`,
      notes: ["Enter the public key only (.pub), never your private key."],
      ok: "Enable SSH",
      danger: true,
      init: () => { $("sshkey").focus(); $("sshkey").addEventListener("keydown", ev => { if (ev.key === "Enter") { ev.preventDefault(); $("dok").click(); } }); },
      check: () => { key = val(); return key ? (SSHKEY.test(key) ? "" : "This is not an ssh-ed25519 public key") : SSHD.keys ? "" : "Enter your public key"; },
    });
    if (!ok) return;
    body = key ? "1\n" + key : "1";
  }
  SSHD.busy = true; $("sshsw").disabled = true;
  try {
    sshRender(await helper("/api/ssh", body));
    toast(SSHD.on ? "SSH enabled on port 22" : "SSH disabled");
  } catch (err) { toast("SSH: " + err.message, true); }
  finally { SSHD.busy = false; $("sshsw").disabled = false; }
});

// ---------- Developer: Elegoo Cloud / Matrix app opt-in toggle ----------
const CLOUD = {busy: false, avail: false, on: false};
function cloudRender(on, boot) {
  const sw = $("cloudsw"), sub = $("cloudsub");
  if (!sw || !sub) return;
  if (document.activeElement !== sw) sw.checked = on;
  sub.textContent = on
    ? (boot ? "Allowed (Matrix app & account binding enabled · decline any official OTA prompts on the printer)" : "Allowed (this boot only)")
    : "Blocked (default · prevents official Elegoo OTA updates from overwriting CFW)";
}
async function cloudPoll() {
  if (CLOUD.busy || !$("cloudsw")) return;
  try {
    const r = await fetch(HELPER + "/api/cloud", {cache: "no-store"});
    if (!r.ok) { $("cloudsw").disabled = true; return; }
    const j = await r.json();
    CLOUD.avail = true; CLOUD.on = !!j.on;
    $("cloudsw").disabled = false;
    cloudRender(CLOUD.on, !!j.boot);
  } catch (e) { $("cloudsw").disabled = true; }
}
if ($("cloudsw")) $("cloudsw").addEventListener("click", async e => {
  e.preventDefault();
  if (CLOUD.busy || !CLOUD.avail) return;
  if (!AUTH.in && !await loginAsk()) return;
  const want = CLOUD.on ? 0 : 1;
  if (want && !await ask({
    title: "Allow Elegoo Cloud?",
    body: "This unblocks Elegoo/Chitu cloud servers so the <b>Elegoo Matrix mobile app</b> and account binding can connect.<br><br><b>Warning:</b> Official Elegoo OTA firmware update notifications may appear on the printer touchscreen. <b>Do not accept official OTA updates</b> while running CFW.",
    ok: "Allow cloud"
  })) return;
  CLOUD.busy = true; $("cloudsw").disabled = true;
  try {
    const j = await helper("/api/cloud", String(want));
    CLOUD.on = !!j.on;
    $("cloudsw").checked = CLOUD.on;
    cloudRender(CLOUD.on, !!j.boot);
    toast(CLOUD.on ? "Elegoo Cloud allowed (Matrix app enabled)" : "Elegoo Cloud blocked (restart printer to drop active sessions)");
  } catch (err) { toast("Cloud: " + err.message, true); }
  finally { CLOUD.busy = false; $("cloudsw").disabled = false; }
});

// ---------- 16K Strain Gauge 5 Hz <-> 40 Hz Mode Toggle (GET /api/gauge/info, POST /api/gauge/mode) ----------
const GMODE = {supported: false, busy: false, file_mode: "", live_mode: "", pending: false, auto_notice: false, version: "", date: "", next_version: "", next_date: ""};
function gaugeNoticeAck() {
  GMODE.auto_notice = false;
  fetch(HELPER + "/api/gauge/notice/ack", {method: "POST", body: ""}).catch(() => {});
}
function gaugeModeRender() {
  const row = $("gmoderow"), sw = $("gmodesw"), pill = $("gmodepill"), sub = $("gmodesub");
  if (!row || !sw) return;
  row.hidden = !GMODE.supported;
  if (!GMODE.supported) return;
  sw.checked = GMODE.file_mode === "40hz";
  if (pill) {
    if (GMODE.pending) {
      pill.textContent = "Power cycle needed";
      pill.className = "dlpill red";
    } else if (GMODE.file_mode === "40hz") {
      pill.textContent = "40 Hz · v" + (GMODE.version || "?");
      pill.className = "dlpill on";
    } else if (GMODE.file_mode === "5hz") {
      pill.textContent = "Stock 5 Hz · v" + (GMODE.version || "?");
      pill.className = "dlpill";
    } else {
      pill.textContent = "Custom · v" + (GMODE.version || "?");
      pill.className = "dlpill red";
    }
  }
  if (sub) {
    if (GMODE.pending) {
      sub.textContent = `Staged ${GMODE.file_mode === "40hz" ? "40 Hz" : "Stock 5 Hz"} (v${GMODE.version}) · live sensor is still ${GMODE.live_mode === "40hz" ? "40 Hz" : "5 Hz"} — perform a physical power cycle.`;
    } else if (GMODE.file_mode === "40hz") {
      sub.textContent = `Running at 40 Hz (v${GMODE.version} · ${GMODE.date}) — recommended for Full Auto Tilt Control; switch back to Stock 5 Hz anytime (next switch bumps to v${GMODE.next_version}). Power cycle required.`;
    } else {
      sub.textContent = `Running Stock 5 Hz (v${GMODE.version} · ${GMODE.date}) — 40 Hz is recommended for Full Auto Tilt Control (next switch bumps to v${GMODE.next_version}). Power cycle required.`;
    }
  }
}
function gaugeModeSyncLive(hz) {
  if (!GMODE.supported || !(hz > 0)) return;
  const lm = hz >= 12 ? "40hz" : "5hz";
  const pend = (GMODE.file_mode === "40hz" && lm === "5hz") || (GMODE.file_mode === "5hz" && lm === "40hz");
  const changed = lm !== GMODE.live_mode || pend !== GMODE.pending;
  GMODE.live_mode = lm;
  GMODE.pending = pend;
  if (changed) {
    gaugeModeRender();
    if (typeof welcomeRender === "function") welcomeRender();
  }
  if (!pend) {
    try {
      const rb = JSON.parse(localStorage.getItem(K_UPD_REBOOT) || "null");
      if (rb && rb.build && /^(40 Hz|Stock 5 Hz) \(v/.test(rb.build)) {
        localStorage.removeItem(K_UPD_REBOOT);
        cfwShowBadge(cfwLatestRel);
      }
    } catch (e) {}
  }
}
async function gaugeModeLoad() {
  if (GMODE.busy || !$("gmodesw")) return;
  try {
    const r = await fetch(HELPER + "/api/gauge/info", {cache: "no-store"});
    const j = await r.json();
    if (!r.ok || !j.ok || !j.supported) { GMODE.supported = false; gaugeModeRender(); if (typeof welcomeRender === "function") welcomeRender(); return; }
    GMODE.supported = true;
    GMODE.file_mode = j.file_mode || "";
    GMODE.live_mode = j.live_mode || "";
    GMODE.pending = !!j.pending_reboot;
    GMODE.auto_notice = !!j.auto_notice;
    GMODE.version = j.version || "";
    GMODE.date = j.date || "";
    GMODE.next_version = j.next_version || "";
    GMODE.next_date = j.next_date || "";
    gaugeModeRender();
    if (typeof welcomeRender === "function") welcomeRender();
    if (GMODE.pending && !cfwGetReboot()) {
      cfwSetReboot((GMODE.file_mode === "40hz" ? "40 Hz" : "Stock 5 Hz") + " (v" + (GMODE.version || "?") + ")");
    }
  } catch (e) {}
}
if ($("gmodesw")) $("gmodesw").addEventListener("click", async e => {
  e.preventDefault();
  if (GMODE.busy || !GMODE.supported) return;
  if (!AUTH.in && !await loginAsk()) return;
  await gaugeModeLoad();
  const want = GMODE.file_mode === "40hz" ? "5hz" : "40hz";
  const wantLbl = want === "40hz" ? "40 Hz" : "Stock 5 Hz";
  const curLbl = GMODE.file_mode === "40hz" ? "40 Hz" : GMODE.file_mode === "5hz" ? "Stock 5 Hz" : (GMODE.file_mode || "unknown");
  if (!await ask({
    title: want === "40hz" ? "Enable Force Sensor 40 Hz mode?" : "Switch back to Stock 5 Hz mode?",
    ok: want === "40hz" ? "Install 40 Hz mode" : "Install Stock 5 Hz",
    body: `<b>Current file:</b> ${esc(curLbl)} (<code>v${esc(GMODE.version || "?")}</code> · ${esc(GMODE.date || "?")})<br>` +
      `<b>New mode:</b> <b>${esc(wantLbl)}</b> (header automatically bumped to <code>v${esc(GMODE.next_version || "?")}</code> · ${esc(GMODE.next_date || "?")})<br>` +
      `<p class="sub">The STM32G0 gauge bootloader only accepts a higher header version, so every switch bumps the version automatically to keep 5 Hz ↔ 40 Hz reversible.</p>` +
      `<p style="color:var(--warn)"><b>Physical power cycle required:</b> after installing, switch the printer OFF and back ON using its physical power switch so <code>chitu</code> flashes the gauge board at boot.</p>` +
      (want === "40hz"
        ? `<p style="color:var(--warn)"><b>Note for restoring stock firmware later:</b> Elegoo's stock image cannot downgrade the gauge board. Switch this toggle back OFF (to Stock 5 Hz) and power-cycle before restoring stock firmware.</p>`
        : "") +
      pwBox("dpw", "Printer password", "current-password") + `<div class="derr" data-err></div>`,
    init: () => pwEnter(["dpw"]),
    check: () => $("dpw").value ? "" : "Enter the printer password"
  })) { pwTake("dpw"); gaugeModeRender(); return; }
  const pw = pwTake("dpw");
  GMODE.busy = true; $("gmodesw").disabled = true;
  try {
    const res = await helper("/api/gauge/mode", withAuth("GAUGE MODE " + want, pw));
    GMODE.busy = false;
    cfwSetReboot(`${wantLbl} (v${res.version})`);
    await gaugeModeLoad();
    toast(`${wantLbl} staged (v${res.version}) — perform a physical power cycle now!`);
    await ask({
      title: `${wantLbl} staged`,
      ok: "OK",
      cancel: false,
      body: `<b>Mode staged:</b> ${esc(wantLbl)} (<code>v${esc(res.version)}</code> · ${esc(res.date)})` +
        `<p style="color:var(--warn)"><b>Power cycle required:</b> switch the printer OFF and back ON using its physical power switch. On boot, the printer will automatically flash the STM32G0 gauge board over YMODEM.</p>`
    });
  } catch (err) {
    toast("Gauge mode: " + err.message, true);
  } finally {
    GMODE.busy = false; $("gmodesw").disabled = false; gaugeModeRender();
  }
});

// ---------- 16K STM32G0 Bootloader Dump (POST /api/cmd "bldump", GET /api/stm32_bl.bin) ----------
if ($("bldumpbtn")) $("bldumpbtn").addEventListener("click", async () => {
  try {
    await cmd("bldump");
    toast("STM32 bootloader dump started (~15 s at 5 Hz)…");
  } catch (err) {
    toast("Dump BL: " + err.message, true);
  }
});
if ($("bldlbtn")) $("bldlbtn").addEventListener("click", async () => {
  try {
    const r = await helperGet("/api/stm32_bl.bin");
    if (!r.ok) throw new Error("HTTP " + r.status);
    const blob = await r.blob();
    const a = document.createElement("a");
    a.href = URL.createObjectURL(blob);
    a.download = "stm32_bl.bin";
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 60000);
    toast("Downloaded stm32_bl.bin (" + blob.size + " B)");
  } catch (err) {
    toast("Download BL: " + err.message, true);
  }
});

// ---------- Developer: 1-click Diagnostic logs bundle (GET /api/diag) ----------
if ($("diagdl")) $("diagdl").addEventListener("click", async () => {
  const b = $("diagdl"), orig = b.textContent;
  b.disabled = true; b.textContent = "Packing…";
  try {
    const r = await helperGet("/api/diag");
    if (!r.ok) {
      let msg = "HTTP " + r.status;
      try { const j = await r.json(); if (j && j.error) msg = j.error; } catch (e) {}
      throw new Error(msg);
    }
    const cd = r.headers.get("Content-Disposition") || "";
    const m = cd.match(/filename="([^"]+)"/);
    const fname = m ? m[1] : "cfw_diag.tar.gz";
    const blob = await r.blob();
    const u = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = u; a.download = fname;
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(u), 60000);
    toast(`Diagnostic logs downloaded (${(blob.size / 1024).toFixed(0)} KB)`);
  } catch (err) {
    toast("Diagnostic logs: " + err.message, true);
  } finally {
    b.textContent = orig; b.disabled = false;
  }
});

// ---------- settings profiles ----------
// Standard = the single snapshot sglog/SETTINGS (live.json wait.snap), the others sglog/profiles/<name>.txt (same one-line format,
// parsed here only to show / compare the values; the printer applies them: "settings restore NAME"). A print file remembers its
// profile in sglog/fileprofile/<stem>.txt (sgwebd /api/fprof). Needs wait.pf = 1 (library with named profiles), else the old buttons.
const STD = "Standard", PRDIR = SGLOG + "profiles/", FPDIR = SGLOG + "fileprofile/";
const PF = {list: [], links: {}, sel: STD, diffOnly: false, lastListHtml: "", lastGridHtml: ""};
const pfOn = () => { const W = wait(); return !!(W && W.pf); };
function snapParse(text) {                               // v2 "#sgprof 2" key=value OR legacy positional (sgwait.c load_snap); null = invalid
  const raw = String(text || "").trim();
  if (!raw) return null;
  if (raw.startsWith("#sgprof")) {
    const x = {auto: 1, hp: 9, tpre: 0, tprint: 0};
    let haveW = false, haveT = false;
    for (const line of raw.split(/\r?\n/)) {
      const s = line.trim();
      if (!s || s[0] === "#") continue;
      const eq = s.indexOf("=");
      if (eq < 1) continue;
      const k = s.slice(0, eq).trim(), vals = s.slice(eq + 1).trim();
      if (!vals) continue;
      const v = vals.split(/\s+/).map(Number);
      if (v.some(n => !isFinite(n))) continue;
      if (k === "t" && v.length >= 1 && v[0] > 0) { x.t = v[0]; haveT = true; }
      else if (k === "wait" && v.length >= 7) {
        x.dw = v[0]; x.wh = v[1]; x.grad = v[2]; x.win = v[3]; x.min = v[4]; x.db = v[5]; x.wt = v[6];
        if (v.length >= 8) x.maxw = v[7];
        haveW = true;
      } else if (k === "wearly" && v.length >= 4) x.we = v.slice(0, 4);
      else if (k === "auto" && v.length >= 1) x.auto = v[0];
      else if (k === "heat" && v.length >= 3) { x.hp = v[0]; x.tpre = v[1]; x.tprint = v[2]; }
      else if (k === "tilt" && v.length >= 13) x.tilt = v.slice(0, 13);
      else if (k === "tcs" && v.length >= 1) x.tcs = v[0];
      else if (k === "slow" && v.length >= 6) x.slow = v.slice(0, 6);
      else if (k === "sen" && v.length >= 1) x.sen = v[0];
      else if (k === "ui" && v.length >= 2) x.ui = [v[0], v[1]];
      else if (k === "gs" && v.length >= 3) x.gs = v.slice(0, 3);
      else if (k === "ov" && v.length >= 1) x.ov = v[0];
      else if (k === "beep" && v.length >= 1) x.beep = v[0];
      else if (k === "zo" && v.length >= 1) x.zo = v[0];
      else if (k === "t2" && v.length >= 1) x.t2 = v[0];
      else if (k === "jl" && v.length >= 1) x.jl = v[0];
      else if (k === "dl" && v.length >= 5) x.dl = v.length >= 6 ? v.slice(0, 6) : v.slice(0, 5);
      else if (k === "fan" && v.length >= 7) x.fan = v.slice(0, 7);
      else if (k === "peel" && v.length >= 8) x.peel = v.length >= 9 ? v.slice(0, 9) : v.slice(0, 8);
      else if (k === "tauto" && v.length >= 2) x.tauto = [v[0], v[1], v.length >= 3 ? v[2] : 0];
      else if (k === "vat" && v.length >= 2) x.vat = v.length >= 3 ? [v[0], v[1], v[2]] : [v[0], v[1]];
      // unknown keys & extra trailing values are intentionally ignored for forward compatibility
    }
    return haveW && haveT ? x : null;
  }
  const v = raw.split(/\s+/).map(Number), n = v.length;
  if ((n < 71 && ![12, 25, 33, 38, 42, 47, 48, 63, 68, 69].includes(n)) || v.some(x => !isFinite(x))) return null;
  const x = {dw: v[0], wh: v[1], grad: v[2], win: v[3], min: v[4], db: v[5], wt: v[6], auto: v[7], hp: v[8], tpre: v[9], tprint: v[10], t: v[11]};
  if (n >= 25) x.tilt = v.slice(12, 25);
  if (n >= 33) { x.slow = v.slice(25, 31); x.ui = [v[31], v[32]]; }
  if (n >= 38) { x.gs = [v[33], v[34], v[35]]; x.ov = v[36]; x.beep = v[37]; }
  if (n >= 42) { x.zo = v[38]; x.t2 = v[39]; x.sen = v[40]; x.jl = v[41]; }
  if (n >= 47) x.dl = v.slice(42, 47);
  if (n >= 48) x.tcs = v[47];
  if (n >= 63) { x.fan = v.slice(48, 55); x.peel = v.slice(55, 63); }
  if (n === 68) x.w2 = v.slice(63, 68);
  if (n >= 69) { if (v[68] !== 1) return null; x.maxw = v[63]; x.we = v.slice(64, 68); }
  if (n >= 71) x.vat = [v[69], v[70]];
  return x;
}
const profAll = () => { const W = wait(); return (W && W.snap ? [{name: STD, snap: W.snap}] : []).concat(PF.list); };
const profCmd = (verb, name) => `settings ${verb}` + (name === STD ? "" : " " + name);
const profUsed = name => files.filter(f => PF.links[stemOf(f.name)] === name).length;
const fmtSaved = t => new Date(t * 1000).toLocaleString([], {hour12: false, timeZone: "UTC"});
async function loadProfiles() {
  const list = [], links = {};
  const readDir = async (dir, fn) => {
    let items = []; try { items = await listDir(dir); } catch (e) { return; }        // the folder does not exist before the first save
    for (const f of items) {
      if (f.size < 0 || !/\.txt$/i.test(f.name)) continue;
      try {
        const r = await fetch(dir + encodeURIComponent(f.name) + "?m=" + f.mtime, {cache: "no-store"});
        if (r.ok) fn(f.name.slice(0, -4), await r.text());
      } catch (e) {}
    }
  };
  await readDir(PRDIR, (name, text) => { const snap = snapParse(text); if (snap) list.push({name, snap}); });
  await readDir(FPDIR, (stem, text) => { links[stem] = text.trim(); });
  PF.list = list.sort((a, b) => a.name.localeCompare(b.name)); PF.links = links;
  setRender(); renderFiles();
}
const SAVE_ICON = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M5 4h11l3 3v13H5zM8 4v5h7V4M8 20v-6h8v6"/></svg>';
function profRender() {
  const W = wait(), all = profAll(), now = setNow();
  for (const id of ["setsave", "setdef"]) $(id).disabled = !W;
  $("setsave").textContent = "+ Save as…"; $("setrestore").hidden = true;
  if (!all.some(p => p.name === PF.sel)) PF.sel = all.length ? all[0].name : null;
  $("setrestore").disabled = !PF.sel;
  $("setinfo").textContent = all.length
    ? `${all.length} profile${all.length === 1 ? "" : "s"} saved on the printer · hardware calibration (k) stays separate`
    : "No settings saved on the printer yet · click + Save as… to create one";
  $("plist").hidden = !all.length;
  const html = all.map(p => {
    const u = profUsed(p.name), sel = p.name === PF.sel, diffs = now ? setDiff(p.snap).length : -1;
    const pills = (diffs === 0 ? `<span class="pf-pill ok">Active now</span>` : diffs > 0 ? `<span class="pf-pill warn">${diffs} change${diffs === 1 ? "" : "s"}</span>` : "") +
      (u ? `<span class="pf-pill neu">${u} file${u === 1 ? "" : "s"}</span>` : "");
    return `<li class="${sel ? "sel" : ""}" data-p="${esc(p.name)}"><input type="radio" name="prof" ${sel ? "checked" : ""} aria-label="Select profile ${esc(p.name)}">
      <div class="minw0"><div class="pname"><span class="fn">${esc(p.name)}</span>${pills}</div><div class="sub">Saved ${fmtSaved(p.snap.t)}</div></div>
      <div class="fa"><button class="btn" data-pa="over" data-tip-t="Save Settings" data-tip-d="Overwrite this profile with the printer's current settings">Save settings</button>` +
      `<button class="btn${sel ? " primary" : ""}" data-pa="rest" data-tip-t="Restore Profile" data-tip-d="Apply this profile's settings to the printer">Restore</button>` +
      (p.name === STD ? "" : `<button class="btn danger" data-pa="del" data-tip-t="Remove Profile" data-tip-d="Permanently remove this profile from the printer">Remove</button>`) + `</div></li>`;
  }).join("");
  if (PF.lastListHtml !== html) { PF.lastListHtml = html; $("plist").innerHTML = html; }
  const sp = all.find(p => p.name === PF.sel);
  $("setinsphead").hidden = !sp;
  if (sp) {
    $("sumhead").textContent = sp.name + " · values";
    const total = setRows(sp.snap).length, dCount = now ? setDiff(sp.snap).length : 0;
    if (dCount === 0 && PF.diffOnly) PF.diffOnly = false;
    const sf = $("setfilt");
    if (sf) {
      sf.hidden = dCount === 0;
      const bAll = sf.querySelector('[data-sf="all"]'), bDif = sf.querySelector('[data-sf="diff"]');
      if (bAll) { bAll.textContent = `All (${total})`; bAll.classList.toggle("on", !PF.diffOnly); }
      if (bDif) { bDif.textContent = `Changes only (${dCount})`; bDif.classList.toggle("on", PF.diffOnly); }
    }
  }
  const rows = sp ? setRenderGrid(sp.snap, now, PF.diffOnly)
    : `<div class="set-tile"><div class="set-tile-h">System</div><div class="set-kv dim"><span class="k">Force calibration k</span><span class="v">${L.k} · Full backup only</span></div></div>`;
  if (PF.lastGridHtml !== rows) { PF.lastGridHtml = rows; $("setsum").innerHTML = rows; }
}
if ($("setfilt")) $("setfilt").addEventListener("click", e => {
  const b = e.target.closest("button[data-sf]"); if (!b) return;
  PF.diffOnly = b.dataset.sf === "diff";
  profRender();
});
function setDiff(snap) {                                 // [label, now, in the profile] of the rows that differ
  const now = new Map(setRows(setNow(), snap).map(r => [r[0], r[1]]));
  return setRows(snap).filter(r => now.has(r[0]) && now.get(r[0]) !== r[1]).map(r => [r[0], now.get(r[0]), r[1]]);
}
const diffHtml = snap => { const d = setDiff(snap);
  return d.length ? `<div class="sub" style="margin-top: 10px">These settings change (${d.length}):</div><div class="chg">` +
      d.map(r => `<span>${r[0]}</span><b>${esc(r[1])} <i>→</i> ${esc(r[2])}</b>`).join("") + `</div>` : `<div class="sub" style="margin-top: 10px">No setting changes.</div>`; };
const PNAME = /^[A-Za-z0-9_.-]([A-Za-z0-9 _.-]{0,30}[A-Za-z0-9_.-])?$/;
$("plist").addEventListener("click", async e => {
  const li = e.target.closest("li[data-p]"); if (!li) return;
  const name = li.dataset.p, b = e.target.closest("button[data-pa]");
  if (!b) { PF.sel = name; return profRender(); }
  if (b.dataset.pa === "rest") { PF.sel = name; return profRestore(name); }
  if (b.dataset.pa === "over") {
    if (!await ask({title: `Overwrite “${name}”?`, body: "Replaces the profile with the settings now on the printer:" + setList(setNow()), ok: "Overwrite"})) return;
    try { await cmd(profCmd("save", name)); toast(`Profile ${name} saved`); } catch (err) { toast("Profile: " + err.message, true); }
  } else {
    if (!await ask({title: `Remove profile “${name}”?`, body: `Are you sure you want to permanently remove <b>${esc(name)}</b> from the printer?${profUsed(name) ? " Files linked to it will fall back to “Keep the settings as they are now”." : ""}`, ok: "Remove", danger: true})) return;
    try { await helper("/api/profdel", name); toast(`Profile ${name} removed`); } catch (err) { toast("Profile: " + err.message, true); }
  }
  loadProfiles();
});
$("cfgbackup").addEventListener("click", async () => {
  const b = $("cfgbackup"), orig = b.textContent;
  b.disabled = true; b.textContent = "Packing…";
  try {
    const r = await helperGet("/api/config/backup");
    if (!r.ok) {
      let msg = "HTTP " + r.status;
      try { const j = await r.json(); if (j && j.error) msg = j.error; } catch (e) {}
      throw new Error(msg);
    }
    const cd = r.headers.get("Content-Disposition") || "";
    const m = cd.match(/filename="([^"]+)"/);
    const rawName = m ? m[1] : "cfw_backup.tar.gz";
    const ab = await r.arrayBuffer();
    const fname = rawName.replace(/\.(tar\.gz|tgz|gz)$/i, "") + ".json";
    const payload = JSON.stringify({
      format: "cfw-backup-v1",
      encoding: "tar.gz+base64",
      filename: rawName,
      size: ab.byteLength,
      data: bufToB64(ab)
    });
    const blob = new Blob([payload], {type: "application/json"});
    const u = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = u; a.download = fname;
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(u), 60000);
    toast(`Full backup downloaded (${(blob.size / 1024).toFixed(1)} KB)`);
  } catch (err) {
    toast("Backup: " + err.message, true);
  } finally {
    b.textContent = orig; b.disabled = false;
  }
});
$("cfgrestore").addEventListener("click", async () => {
  if (!AUTH.in && !await loginAsk()) return;
  $("cfgfile").value = "";
  $("cfgfile").click();
});
$("cfgfile").addEventListener("change", async () => {
  const f = $("cfgfile").files && $("cfgfile").files[0];
  $("cfgfile").value = "";
  if (!f) return;
  if (f.size > 4194304) return toast("Backup file is too large (max 4 MB)", true);
  const b = $("cfgrestore"), orig = b.textContent;
  b.disabled = true; b.textContent = "Verifying…";
  let staged = false;
  try {
    const ab = await f.arrayBuffer();
    const u8 = new Uint8Array(ab);
    let i = 0;
    while (i < u8.length && (u8[i] === 0x20 || u8[i] === 0x09 || u8[i] === 0x0a || u8[i] === 0x0d)) i++;
    let b64;
    if (i < u8.length && u8[i] === 0x7b) {
      let j;
      try { j = JSON.parse(new TextDecoder().decode(u8)); } catch (e) { throw new Error("invalid JSON backup file"); }
      if (!j || j.format !== "cfw-backup-v1" || typeof j.data !== "string" || j.data.length < 16) {
        throw new Error("unrecognized CFW backup JSON");
      }
      b64 = j.data;
    } else {
      b64 = bufToB64(ab);
    }
    const st = await helper("/api/config/stage", b64);
    staged = true;
    const machOk = !!(st.has_machine && st.machine_crc_ok && st.target_match);
    const items = [];
    if (st.sglog_count > 0) {
      const bits = [];
      if (st.has_cal) bits.push("Force calibration (k/plate)");
      if (st.has_settings || st.profiles_count > 0) bits.push(`${(st.has_settings ? 1 : 0) + st.profiles_count} configuration profile(s)`);
      if (st.resins_count > 0) bits.push(`${st.resins_count} resin profile(s)`);
      if (st.has_efc) bits.push("Elephant Foot Compensation");
      if (st.has_zlift) bits.push("Z-Lift");
      bits.push(`${st.sglog_count} total config file(s)`);
      items.push(bits.join(" · "));
    }
    const mismatchWarn = !st.target_match
      ? `<p style="color:var(--warn)"><b>Different printer target:</b> backup is from <code>${esc(st.target || "unknown")}</code>, this printer is <code>${esc(st.cur_target || "unknown")}</code>. Machine settings &amp; Flex Plate cannot be restored across different targets and are locked off.</p>`
      : "";
    const machNote = !st.has_machine ? "not in backup"
      : !st.machine_crc_ok ? "CRC invalid — locked off"
      : !st.target_match ? "locked off (target mismatch)"
      : "CRC verified · creates automatic backup first";
    if (!await ask({title: "Restore full backup?", ok: "Restore backup",
      body: `<b>Backup from:</b> ${esc(st.label || st.target || "CFW")} (<code>${esc(st.target || "unknown")}</code>${st.board ? ` · <code>${esc(st.board)}</code>` : ""})<br>` +
        `<b>CFW:</b> <code>${esc(st.build || st.version || "–")}</code> · <b>Created:</b> ${esc(st.created || "–")}` +
        (items.length ? `<div class="sub" style="margin-top:6px">${esc(items.join("; "))}</div>` : "") +
        mismatchWarn +
        `<div class="sg-stack" style="margin-top:10px">` +
          `<label class="hsw"><span>OrbitOS settings, calibrations, profiles, resins &amp; EFC (${st.sglog_count} files)</span><input type="checkbox" id="cfgr_sg" ${st.sglog_count > 0 ? "checked" : "disabled"}></label>` +
          `<label class="hsw"><span>Machine settings &amp; Flex Plate (${machNote})</span><input type="checkbox" id="cfgr_mach" ${machOk ? "checked" : "disabled"}></label>` +
          `<label class="hsw"><span>System flags (telnet / cloud / timezone · ${st.mod_count} files)</span><input type="checkbox" id="cfgr_mod" ${st.mod_count > 0 ? "checked" : "disabled"}></label>` +
        `</div>` +
        `<p class="sub" style="margin-top:8px">An automatic safety backup of your current config is saved on the printer before restoring. Password is never overwritten.</p>` +
        `<p style="color:var(--warn)"><b>Power cycle required:</b> switch the printer OFF and back ON after restoring so all settings and calibrations load cleanly.</p>` +
        pwBox("dpw", "Printer password", "current-password") + `<div class="derr" data-err></div>`,
      init: () => pwEnter(["dpw"]),
      check: () => {
        const any = ($("cfgr_sg") && $("cfgr_sg").checked) || ($("cfgr_mach") && $("cfgr_mach").checked) || ($("cfgr_mod") && $("cfgr_mod").checked);
        if (!any) return "Select at least one section to restore";
        return $("dpw").value ? "" : "Enter the printer password";
      }})) {
      pwTake("dpw");
      try { await helper("/api/config/clear", ""); } catch (e) {}
      return;
    }
    const doSg = $("cfgr_sg") && $("cfgr_sg").checked ? 1 : 0;
    const doMach = $("cfgr_mach") && $("cfgr_mach").checked ? 1 : 0;
    const doMod = $("cfgr_mod") && $("cfgr_mod").checked ? 1 : 0;
    const pw = pwTake("dpw");
    b.textContent = "Restoring…";
    const res = await helper("/api/config/apply", withAuth(`RESTORE CONFIG ${st.created} ${doSg} ${doMach} ${doMod}`, pw));
    staged = false;
    loadProfiles();
    if (typeof rpLoad === "function") rpLoad();
    toast("Backup restored — power cycle the printer now!");
    await ask({title: "Backup restored", ok: "OK", cancel: false,
      body: `<b>Restored:</b> ${res.restored_sglog} CFW config file(s)` +
        (res.restored_machine ? " · Machine settings &amp; Flex Plate" : "") +
        (res.restored_mod ? ` · ${res.restored_mod} system flag(s)` : "") +
        `<br><b>Safety backup saved:</b> <code>${esc(res.backup || "saved")}</code>` +
        `<p style="color:var(--warn)"><b>Power cycle required:</b> switch the printer OFF and back ON using its physical power switch so <code>chitu</code> and <code>libsgtap</code> load all restored settings and calibrations.</p>`});
  } catch (err) {
    if (staged) { try { await helper("/api/config/clear", ""); } catch (e2) {} }
    toast("Restore: " + err.message, true);
  } finally {
    b.textContent = orig; b.disabled = false;
  }
});
async function profSaveAs() {
  const exists = n => profAll().find(p => p.name.toLowerCase() === n.toLowerCase());
  if (!await ask({title: "Save settings as…", ok: "Save profile",
      body: `<label class="sub" for="pfname">Profile name</label><input id="pfname" class="dfield" type="text" maxlength="32" autocomplete="off" spellcheck="false">
        <div class="sub" style="margin-top: 6px">Letters, digits, space, - _ . · up to 32 characters</div><div class="derr" data-err></div>
        <div class="sub" style="margin-top: 6px">Saves these settings:</div>` + setList(setNow()),
      init: () => { $("pfname").focus(); $("pfname").addEventListener("keydown", e => { if (e.key === "Enter") { e.preventDefault(); $("dok").click(); } }); },   // Enter would press the first button = Cancel
      check: () => { const n = $("pfname").value.trim();
        return !PNAME.test(n) ? "Use 1-32 letters, digits, space, - _ . (no space at either end)" :
          n.toLowerCase() === STD.toLowerCase() ? "“Standard” is the first profile: use the overwrite button on its row" : ""; }})) return;
  const name = $("pfname").value.trim(), old = exists(name);
  if (old && !await ask({title: `Replace “${old.name}”?`, body: `A profile with this name exists (saved ${fmtSaved(old.snap.t)}). It is replaced by the settings now on the printer.`, ok: "Replace"})) return;
  try { await cmd(profCmd("save", old ? old.name : name)); PF.sel = old ? old.name : name; toast(`Profile ${PF.sel} saved`); }
  catch (err) { toast("Profile: " + err.message, true); }
  loadProfiles();
}
async function profRestore(name) {
  const target = name || PF.sel;
  const p = profAll().find(x => x.name === target); if (!p) return;
  setDo(profCmd("restore", p.name).slice(9), `Restore “${p.name}”?`, `This sets on the printer (saved ${fmtSaved(p.snap.t)}):` +
    diffHtml(p.snap) + `<p class="sub" style="margin-top:8px">The force calibration (k) is kept. Pre-heat now is not changed.</p>`, "Restore", false, `Profile ${p.name} restored`);
}

