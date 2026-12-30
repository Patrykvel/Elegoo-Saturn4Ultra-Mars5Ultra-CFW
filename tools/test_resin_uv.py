"""Exercise the actual resin file reader and WebGUI codecs without printer I/O."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "mods/src"


class ResinUV(unittest.TestCase):
    def test_profile_and_transitions(self):
        src = (SRC / "sgtap/sgexpo.c").read_text()
        # Isolate the profile state, file reader and layer calculation from chitu.
        code = """
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <fcntl.h>
#include <unistd.h>
#define real_open open
#define real_close close
#define sg_csvdir "."
#define parse_nums(s,v,n) 0
#define is01(x) 0
#define sgtilt_stress_valid(x) 0
"""
        code += next(l for l in src.splitlines(True) if l.startswith("#define E_MAXMS"))
        code += src[src.index("#define RP_ROWS"):src.index("static int sgmx_active", src.index("#define RP_ROWS"))]
        code += src[src.index("static struct {", src.index("#define RP_ROWS")):src.index("static int rp_name_ok")]
        code += src[src.index("static void rp_copy_line"):src.index("static void rp_reset_job")]
        code += """
int main(void) {
    strcpy(rp.name, "test");
    rp_load();
    assert(!rp.err && rp.n == 6);
    int expected[] = {95,95,90,85,80,75,75};
    for (int i=0; i<7; i++)
        assert(rp_layer_uv(rp.row[0].bottom_uv, rp.row[0].uv, i, rp.row[0].bl, rp.row[0].tl) == expected[i]);
    assert(rp.row[1].bottom_uv == 0 && rp.row[1].uv == 80 && rp.row[1].bl == -1);
    for (int i=2; i<6; i++) assert(rp.row[i].bottom_uv == rp.row[i].uv);
    assert(rp.row[2].uv == 65 && rp.row[3].uv == 70);
    assert(rp_layer_uv(0, 60, 2, 2, 1) == 80);
    assert(rp_layer_uv(60, 0, 2, 2, 1) == 80);
    assert(rp_layer_uv(60, 0, 2, 2, 0) == 0);
}
"""
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d / "resins").mkdir()
            (d / "resins/test.txt").write_text(
                "50 25000 2000 0 0 75 2 3 95\n40 25000 2000 0 0 80 - - 0\n"
                "30 25000 2000 0 0 65 4 0\n25 25000 2000 0 0 70\n"
                "20 25000 2000 0 0\n15 25000 2000\n"
                "10 25000 2000 0 0 80 - - 29\n5 25000 2000 0 0 80 - - 101\n")
            subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                            "-x", "c", "-", "-o", "reader"], cwd=d, input=code, text=True, check=True)
            subprocess.run(["./reader"], cwd=d, check=True)

    def test_calibration_pwm(self):
        src = (SRC / "www/js/12_calibration.js").read_text()
        code = src[src.index("const GOO_V3_HDR_SZ"):src.index("async function buildCalibrationGOO")]
        code += src[src.index("function efcResolveParams"):src.index("window.efcResolveCalParams =")]
        code += """
const assert = require("node:assert/strict");
const L = {expo:{rp:{name:"Test"}}}, RP = {list:[{name:"Test",rows:[{um:50,buv:"95",uv:"75"}]}]};
const {botUvPct, uvPct} = efcResolveParams();
const writeStr = () => {}, makeRGB565Thumb = () => [];
const hdr = new DataView(buildGooV3Header({tgt:{tid:"test"},botPwm:242,pwm:191}).buffer);
assert.equal(hdr.getUint16(0x2fb71), 242);
assert.equal(hdr.getUint16(0x2fb73), 191);
[95,95,90,85,80,75].forEach((pct,i) => {
    const pwm = gooLayerUV(i,2,3,botUvPct,uvPct);
    const rec = buildGooLayerRec(1,2,3,pwm,[],0);
    assert.equal(new DataView(rec.buffer).getUint16(62), Math.round(pct * 255 / 100));
});
"""
        subprocess.run(["node", "-"], input=code, text=True, check=True)

    def test_editor(self):
        src = (SRC / "www/js/07_expo_flex.js").read_text()
        code = src[src.index("const rpFmtW"):src.index("const rpAct")]
        code += src[src.index("const rpSecToMs"):src.index("function rpRender")]
        code += """
const assert = require("node:assert/strict"), parseDec = Number;
for (const suffix of ["75 2 3 95", "80 - - 0", "0 5 0 90", "70", "70 4 2"]) {
    const row = "50 25000 2000 0 0 " + suffix;
    const profile = rpParse(row);
    assert.equal(rpCheck(profile, "Test").lines[0], row);
    if (suffix === "70") assert.equal(profile.rows[0].buv, "70");
    profile.rows[0].buv = "29";
    assert.ok(rpCheck(profile, "Test").err);
}
"""
        subprocess.run(["node", "-"], input=code, text=True, check=True)


if __name__ == "__main__":
    unittest.main()
