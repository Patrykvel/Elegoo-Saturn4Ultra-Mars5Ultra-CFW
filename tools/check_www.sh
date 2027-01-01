#!/usr/bin/env bash
# One-shot WebGUI verification: build + check + strict design-system audit + gz-stub size + JS/DOM/GOO RLE smoke tests.
# Usage: bash tools/check_www.sh [--no-build]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

NO_BUILD=0
for arg in "$@"; do
  case "$arg" in
    --no-build) NO_BUILD=1 ;;
    -h|--help)
      echo "Usage: bash tools/check_www.sh [--no-build]"
      exit 0
      ;;
    *) echo "Unknown arg: $arg" >&2; exit 2 ;;
  esac
done

if [ "$NO_BUILD" -eq 0 ]; then
  python3 tools/build_www.py
fi
python3 tools/build_www.py --check
python3 tools/audit_gui.py --strict

TMP_GZ="$(mktemp -d)"
trap 'rm -rf "$TMP_GZ"' EXIT
python3 tools/minify_www.py --gz-stub mods/customer/mod/www/index.html "$TMP_GZ" >/dev/null
GZ_BYTES="$(stat -c%s "$TMP_GZ/app.gz.bin")"
STUB_BYTES="$(stat -c%s "$TMP_GZ/index.html")"
echo "GZ    app.gz.bin=${GZ_BYTES}B ($(( (GZ_BYTES + 1023) / 1024 )) KB), stub=${STUB_BYTES}B"

node - <<'NODE'
const fs = require("fs");
const vm = require("vm");

const html = fs.readFileSync("mods/customer/mod/www/index.html", "utf8");
const bodyStart = html.indexOf("<body");
const mainScriptStart = html.lastIndexOf("<script>");
const mainScriptEnd = html.lastIndexOf("</script>");
if (bodyStart < 0 || mainScriptStart < 0 || mainScriptEnd <= mainScriptStart) {
  throw new Error("Could not locate <body> or main <script> in index.html");
}

// 1) Duplicate HTML DOM IDs
const bodyHtml = html.slice(bodyStart, mainScriptStart);
const seen = new Set(), dups = new Set();
for (const m of bodyHtml.matchAll(/\bid="([^"]+)"/g)) {
  if (seen.has(m[1])) dups.add(m[1]);
  seen.add(m[1]);
}
if (dups.size) throw new Error("Duplicate HTML IDs: " + [...dups].join(", "));

// 2) Main JS syntax check
const jsSrc = html.slice(mainScriptStart + 8, mainScriptEnd);
new vm.Script(jsSrc, { filename: "index.html:script" });

// 2b) User Manual chapter anchor check (every manual.html#<slug>, CARD_MANUAL, manualBtnHtml must exist in docs/user_manual.html)
const manualPath = "docs/user_manual.html";
if (fs.existsSync(manualPath)) {
  const manHtml = fs.readFileSync(manualPath, "utf8");
  const manIds = new Set([...manHtml.matchAll(/<section[^>]*\bid="([^"]+)"/g)].map(m => m[1]));
  const refs = new Set();
  for (const m of bodyHtml.matchAll(/manual\.html#([a-z0-9_-]+)/gi)) refs.add(m[1]);
  const cm = jsSrc.match(/const CARD_MANUAL\s*=\s*\{([\s\S]*?)\};/);
  if (cm) for (const m of cm[1].matchAll(/:\s*\[\s*"([^"]+)"/g)) refs.add(m[1]);
  for (const m of jsSrc.matchAll(/manualBtnHtml\(\s*"([^"]+)"/g)) refs.add(m[1]);
  const missing = [...refs].filter(r => !manIds.has(r));
  if (missing.length) throw new Error("Broken manual.html anchors (missing in docs/user_manual.html): " + missing.join(", "));
  const numeric = [...refs].filter(r => /^ch-\d+$/.test(r));
  if (numeric.length) throw new Error("Numeric #ch-N manual anchors forbidden (use semantic slugs): " + numeric.join(", "));
}

// 2c) Number format: every grouped number goes through fmtNum() (System → Number format), display text only
const wwwJs = "mods/src/www/js/";
for (const f of fs.readdirSync(wwwJs)) {
  const own = fs.readFileSync(wwwJs + f, "utf8").split("\n").filter(l => !l.startsWith("const fmtNum ="));
  const bad = own.findIndex(l => /toLocaleString\((?:"en-US")?\)/.test(l));
  if (bad >= 0) throw new Error(`${f}: use fmtNum() for grouped numbers: ${own[bad].trim().slice(0, 120)}`);
}
const coreSrc = fs.readFileSync(wwwJs + "01_core.js", "utf8").split("\n").filter(l => /^const (NUM_SEPS|NUM_DECS|NF|fmtDec|fmtNum|fmtFix|fmtG) =/.test(l)).join("\n");
for (const [saved, want] of [[null, "1,740|-12,345|999|1.5|0.4|1,740.5"], ["comma", "1,740|-12,345|999|1.5|0.4|1,740.5"],
                             ["space", "1\u00a0740|-12\u00a0345|999|1.5|0.4|1\u00a0740.5"],
                             ["none", "1740|-12345|999|1.5|0.4|1740.5"],
                             ["eu", "1\u00a0740|-12\u00a0345|999|1,5|0,4|1\u00a0740,5"],
                             ["constructor", "1,740|-12,345|999|1.5|0.4|1,740.5"]]) {
  const got = vm.runInNewContext(`${coreSrc}\n[fmtG(1740.4), fmtNum(-12345), fmtG(999), fmtG(1.5), fmtG(0.4), fmtNum(1740.5)].join("|")`, {localStorage: {getItem: () => saved}});
  if (got !== want) throw new Error(`Number format "${saved}": got ${got}, want ${want}`);
}

// 3) Procedural .goo V3.0 RLE smoke tests across all 3 printer targets (12K / 16K / M5U)
const calSrc = fs.readFileSync("mods/src/www/js/12_calibration.js", "utf8");
const fakeCtx = () => new Proxy({
  getImageData(_x, _y, w, h) { return { data: new Uint8ClampedArray(w * h * 4) }; },
  measureText(s) { return { width: String(s).length * 6 }; },
  createLinearGradient() { return { addColorStop() {} }; },
  createRadialGradient() { return { addColorStop() {} }; },
}, { get(t, k) { return k in t ? t[k] : () => {}; } });
const fakeEl = () => ({
  value: "", textContent: "", innerHTML: "", checked: false, disabled: false,
  width: 0, height: 0, style: {}, dataset: {},
  classList: { add() {}, remove() {}, toggle() {}, contains: () => false },
  addEventListener() {}, removeEventListener() {}, click() {}, remove() {},
  setAttribute() {}, getAttribute: () => "", appendChild() {}, removeChild() {},
  append() {}, prepend() {}, replaceChildren() {}, focus() {}, select() {},
  querySelector: () => fakeEl(), querySelectorAll: () => [],
  getContext: fakeCtx, getBoundingClientRect: () => ({ width: 300, height: 200, left: 0, top: 0 }),
});
const fakeDoc = {
  createElement(tag) {
    if (tag === "canvas") return { width: 0, height: 0, getContext: fakeCtx };
    return fakeEl();
  },
  getElementById: fakeEl,
  querySelector: fakeEl,
  querySelectorAll: () => [],
  addEventListener() {},
  documentElement: fakeEl(),
  body: { appendChild() {}, removeChild() {} },
};

let lastBlob = null;
const sandbox = {
  window: {},
  document: fakeDoc,
  localStorage: { getItem: () => null, setItem() {}, removeItem() {} },
  MutationObserver: class { observe() {} disconnect() {} },
  ResizeObserver: class { observe() {} disconnect() {} },
  getComputedStyle: () => ({ getPropertyValue: () => "" }),
  Blob, Uint8Array, Uint8ClampedArray, Uint16Array, Uint32Array, Int32Array, Float32Array, DataView, ArrayBuffer,
  Math, Date, Map, Set, Number, String, Array, Object, Promise, setTimeout, clearTimeout,
  console,
  URL: { createObjectURL(b) { lastBlob = b; return "blob:test"; }, revokeObjectURL() {} },
  $: fakeEl,
  $$: () => [],
  parseDec: v => parseFloat(String(v).replace(",", ".")),
  esc: s => String(s),
  calToast: () => {},
  sdcpAck: async () => ({}),
  addEventListener() {},
  S: { target_id: "s4u12k_revB", rp: { active: "TestResin", list: [{ name: "TestResin", lh: 50, bot: 25, exp: 2.0, wait: 1.5, bot_wait: 2.0, uv: 100, bot_n: 5, trans_n: 5 }] } },
};
sandbox.window = sandbox;
vm.runInNewContext(calSrc, sandbox, { filename: "12_calibration.js" });

function verifyGoo(buf, expectedW, expectedH, label) {
  const u8 = new Uint8Array(buf);
  const dv = new DataView(buf);
  const magic = String.fromCharCode(...u8.slice(0, 4));
  if (magic !== "V3.0") throw new Error(`${label}: bad magic ${magic}`);
  const hdrSz = dv.getUint32(0x2fb8e, false);
  if (hdrSz !== 0x2fb95) throw new Error(`${label}: bad hdrSz 0x${hdrSz.toString(16)}`);
  const nLayers = dv.getUint32(0x2faee, false);
  const w = dv.getUint16(0x2faf2, false);
  const h = dv.getUint16(0x2faf4, false);
  if (w !== expectedW || h !== expectedH) throw new Error(`${label}: dims ${w}x${h} != ${expectedW}x${expectedH}`);
  const expectedPx = w * h;
  let off = hdrSz;
  for (let L = 0; L < nLayers; L++) {
    if (u8[off + 64] !== 0x0d || u8[off + 65] !== 0x0a) throw new Error(`${label} L${L}: bad rec hdr CRLF`);
    const dataSize = dv.getUint32(off + 66, false);
    if (u8[off + 70] !== 0x55) throw new Error(`${label} L${L}: missing 0x55 marker`);
    const rleStart = off + 71;
    const rleLen = dataSize - 2;
    let sum = 0;
    for (let i = 0; i < rleLen; i++) sum = (sum + u8[rleStart + i]) & 0xff;
    const chk = u8[rleStart + rleLen];
    if (chk !== ((~sum) & 0xff)) throw new Error(`${label} L${L}: bad checksum`);
    if (u8[rleStart + rleLen + 1] !== 0x0d || u8[rleStart + rleLen + 2] !== 0x0a) {
      throw new Error(`${label} L${L}: bad rec tail CRLF`);
    }
    // Decode RLE pixel count
    let px = 0, i = 0;
    while (i < rleLen) {
      const b = u8[rleStart + i++];
      const chunk = b >> 6;
      const lenBits = (b >> 4) & 3;
      let n = b & 0x0f;
      if (chunk === 1 || chunk === 2) { i++; } // grayscale byte
      if (lenBits === 1) n = (b & 0x0f) | (u8[rleStart + i++] << 4);
      else if (lenBits === 2) n = (b & 0x0f) | (u8[rleStart + i++] << 12) | (u8[rleStart + i++] << 4);
      else if (lenBits === 3) n = (b & 0x0f) | (u8[rleStart + i++] << 20) | (u8[rleStart + i++] << 12) | (u8[rleStart + i++] << 4);
      px += n;
    }
    if (px !== expectedPx) throw new Error(`${label} L${L}: decoded ${px} px != ${expectedPx}`);
    off += 70 + dataSize + 2;
  }
  if (u8.length - off !== 11 || u8[off + 7] !== 0x44 || u8[off + 8] !== 0x4c || u8[off + 9] !== 0x50) {
    throw new Error(`${label}: bad EOF trailer (rem=${u8.length - off})`);
  }
  return nLayers;
}

(async () => {
  const targets = [
    { tid: "s4u12k_revB", name: "Saturn 4 Ultra 12K", lcdW: 11520, lcdH: 5120, zMax: 220, mmW: 218.88, mmH: 122.88, mirx: 1, miry: 1 },
    { tid: "s4u16k_revB", name: "Saturn 4 Ultra 16K", lcdW: 15120, lcdH: 6230, zMax: 220, mmW: 211.68, mmH: 118.37, mirx: 1, miry: 1 },
    { tid: "m5u_revB",    name: "Mars 5 Ultra",       lcdW: 8520,  lcdH: 4320, zMax: 165, mmW: 153.36, mmH: 77.76,  mirx: 1, miry: 1 },
  ];
  let checked = 0;
  for (const t of targets) {
    sandbox.SG_TARGET = t;
    const { tid, lcdW: w, lcdH: h } = t;
    lastBlob = null;
    await sandbox.efcGenCalibrationGOO([0, 50, 100, 150, 200, 250], false, () => {}, {});
    verifyGoo(await lastBlob.arrayBuffer(), w, h, `EFC/${tid}`);
    checked++;

    lastBlob = null;
    await sandbox.lvlGenPuckGOO(false, () => {}, { spacers: true });
    verifyGoo(await lastBlob.arrayBuffer(), w, h, `PUCK/${tid}`);
    checked++;

    for (const runMode of ["A", "B"]) {
      lastBlob = null;
      await sandbox.awGenFlatnessGOO({ runMode, botN: 5, transN: 5 }, false, () => {});
      verifyGoo(await lastBlob.arrayBuffer(), w, h, `AW-${runMode}/${tid}`);
      checked++;
    }
  }
  console.log(`NODE  DOM IDs=${seen.size} (0 dups) | JS syntax OK | GOO RLE=${checked}/${checked} PASS`);
})().catch(e => { console.error("FAIL ", e.message); process.exit(1); });
NODE
