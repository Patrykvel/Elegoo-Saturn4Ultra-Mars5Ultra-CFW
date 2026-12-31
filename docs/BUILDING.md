# Building and flashing

## 1. Tools
Linux or WSL2. `tools/setup_env.sh --check` reports what is missing, `tools/setup_env.sh --all` installs it:
`python3`, `xxd`, `xz-utils`, `squashfs-tools`, `mtd-utils` (`mkfs.ubifs`, `ubinize`), `u-boot-tools`,
`fakeroot`, `binwalk`, `binutils`, the ARM cross compiler `gcc-arm-linux-gnueabihf`, and a Python venv
(`.venv`) with `ubi_reader` and `capstone`. `Pillow` (system Python) is only needed for the manual tools.
For the manual screenshots and dashboard tests you also need headless Chrome.

## 2. The stock firmware (not in this repository)
Download the official Elegoo stock firmware matching your exact printer and board revision (per-printer details:
[`docs/printers/README.md`](printers/README.md), checksums: `docs/stock_checksums.txt`, registry: `tools/targets.py`):

| Target | Printer & Revision | Stock FW | `cbd_board_name` | Stock `.bin` MD5 | Unpacked `work/` dir |
|---|---|---|---|---|---|
| `s4u16k_revA` | Saturn 4 Ultra 16K Rev A | `V1.5.9` | `zhinengpai-3dbs009` | `2fa5c763a49e565b963ec0cf87704762` | `work/s4u16k_v159` |
| `s4u16k_revB` | Saturn 4 Ultra 16K Rev B | `V1.5.7B` | `zhinengpai-3dbs009s` | `769c9b1068e9c6d71318a1c49b72208d` | `work/s4u16k_v157B` |
| `s4u12k_revA` | Saturn 4 Ultra 12K Rev A | `V1.5.3` | `zhinengpai-3ds006` | `4d4c681251e0639aa9abee708ccb9b5c` | `work/s4u12k_v153` |
| `s4u12k_revB` | Saturn 4 Ultra 12K Rev B | `V1.5.4B` | `zhinengpai-3ds006s` | `aefc7970734a940e05863824bade1987` | `work/s4u12k_v154B` |
| `m5u_revA` | Mars 5 Ultra Rev A | `V1.4.3` | `zhinengpai-3ds006` | `cd77c955050bfbf5a5c3f29394e15695` | `work/m5u_v143` |
| `m5u_revB` | Mars 5 Ultra Rev B | `V1.5.1B` | `zhinengpai-3ds006s` | `ef430ddac8e5a9c03e068ae242c6985b` | `work/m5u_v151B` |

**Never cross-flash between printers or revisions**, and always unpack on native Linux/WSL ext4 (not `/mnt/c`
NTFS, which breaks `rootfs` device nodes and `fakeroot` inode tracking):

```bash
python3 tools/unpack.py work/s4u16k_v1.5.9.bin  work/s4u16k_v159  --extract-fs
python3 tools/unpack.py work/s4u16k_v1.5.7B.bin work/s4u16k_v157B --extract-fs
python3 tools/unpack.py work/s4u12k_v1.5.3.bin  work/s4u12k_v153  --extract-fs
python3 tools/unpack.py work/s4u12k_v1.5.4B.bin work/s4u12k_v154B --extract-fs
python3 tools/unpack.py work/m5u_v1.4.3.bin     work/m5u_v143     --extract-fs
python3 tools/unpack.py work/m5u_v1.5.1B.bin    work/m5u_v151B    --extract-fs
```
This creates `<work>/manifest.json`, `<work>/raw/*.bin` and `<work>/fs/<volume>/` (the stock `customer` volume
and `rootfs`, whose `lib/` is the glibc 2.28 the library is linked against).
Sanity checks (optional):
* `python3 tools/pack.py <work> out/check.bin` must reproduce the stock md5.
* `python3 tools/analysis/check_addrs.py` verifies all 1,360 signature words across all 6 unpacked `chitu` binaries.

## 3. Password
```bash
tools/mkshadow.sh work/s4u12k_v154B   # any unpacked work/<target> dir; writes mods/customer/mod/shadow (git-ignored)
```
This is the telnet root password **and** the dashboard login. A flash always installs the password of the
image, so build every image with the password you want.

## 4. Library only (fast loop)
```bash
WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh   # -> build/sgtap/libsgtap.so and libsgtap.stripped.so
```
Zero compiler warnings is the rule. The script also checks that no symbol needs a glibc newer than 2.28.

## 5. Image (target auto-detected from `$WORK`)
```bash
WORK=work/s4u16k_v159  VARIANT=normal tools/build_mod.sh <number>_<name>_16k_revA_normal
WORK=work/s4u16k_v157B VARIANT=normal tools/build_mod.sh <number>_<name>_16k_revB_normal
WORK=work/s4u12k_v153  VARIANT=normal tools/build_mod.sh <number>_<name>_12k_revA_normal
WORK=work/s4u12k_v154B VARIANT=normal tools/build_mod.sh <number>_<name>_12k_revB_normal
WORK=work/m5u_v143     VARIANT=normal tools/build_mod.sh <number>_<name>_m5u_revA_normal
WORK=work/m5u_v151B    VARIANT=normal tools/build_mod.sh <number>_<name>_m5u_revB_normal
```
* `tools/targets.py` strictly verifies 5 identity fields (`chitu` SHA-256, stock MD5/size, `cbd_board_name`,
  `#upgrade_bin_version`) and emits `/customer/mod/TARGET` plus the target compile flags (`-DSGTAP_TARGET_*`).
* `VARIANT=normal` (everyday line, includes Multi Exposure) or `aa` (same code plus the experimental display tools).
* Steps: copy the stock customer volume + the overlay `mods/customer/`, add the library and `sgcam`, apply
  `tools/patch_cpu.py` (all 6 targets), `mkfs.ubifs` with the stock parameters, pack with `--only customer`,
  unpack the result again and diff it against what was built.
* Output: `out/<name>/ChituUpgrade.bin` and `out/<name>/MD5SUMS`.
* Optional switches: `RELEASE=1` (uses `mods/release/shadow`, a password file you create, instead of the dev password),
  `CPU_PATCH=0` (leave the stock busy loops of the UI thread), `CPU_UI_MS=<ms>`,
  `BOOTMARK=1` (all 6 targets, USB image only, default 0: `tools/boot_mark.py` adds the OrbitOS logo and name under the
  stock logo of the boot animation — `3001..3036` on `m5u_*`, `2801..2836` on `s4u12k_*`, `2801..2851` on `s4u16k_*`;
  the still LOGO partition picture before it stays stock).
* The image header shows `build <number> · mod <version>` taken from the name and `mods/customer/mod/VERSION`.
* Windows users who only want to build a ready-to-flash image from their stock `.bin` can also use the standalone
  **Saturn 4 Ultra CFW Builder** (`SGPATCH1` delta engine, see `README.md`).

## 6. Flash
1. FAT32 USB stick with **no** `ChituUpgrade.bin` on it yet; copy the new one to its root.
2. **Compare the md5 of the file on the stick** with `out/<name>/MD5SUMS` (`md5sum` on Linux, `Get-FileHash` on
   Windows). The printer does not verify the data.
3. Printer off → insert the stick → power on → wait for the automatic restart → remove the stick.
4. Open `http://<printer-ip>/` and log in with the password from step 3.

## 7. Recovery
* Flash the official stock `ChituUpgrade.bin` the same way (keep your downloaded copy!).
* While the dashboard still works: Settings → Return to stock firmware (verifies the cached stock image, arms
  U-Boot's own updater; needs an idle, homed printer, heating off, no stick; **never cut the power while the
  update bar is shown**; then power-cycle with the switch).
* Without the app: `touch /customer/mod/sgtap_disable` over telnet and reboot disables the library.

## Troubleshooting
* `work/fs/rootfs/lib` missing → run the unpack with `--extract-fs`.
* `mods/customer/mod/shadow missing` → run `tools/mkshadow.sh`.
* `kernel 4.9: UBIFS fmt_version` errors → do not change `tools/build_volume.py`; it refuses wrong parameters.
* After flashing, the dashboard shows the old page → the browser cached it; hard reload.

## Development & test loop
* Host tests (`gcc -Wall -Wextra -Werror -o /tmp/<t> mods/src/sgtap/<t>.c -lm && /tmp/<t>`): `sgdltest.c`, `sgpeeltest.c`,
  `sgmxtest.c` (+ `tools/analysis/mx_mask_check.py`), `sgwtest.c`. They need a host `gcc` (install with `sudo apt install gcc`;
  the cross compiler `arm-linux-gnueabihf-gcc` cannot run them). `sgtest.c` / `sglogtest.c` run on the printer from `/tmp` with a pty pair (see headers).
* WebGUI: edit `mods/src/www/`, assemble with `python3 tools/build_www.py` (`--check` = duplicate element ids).
  Headless-Chrome test: copy of the page without the `location.replace` port redirect, `python3 -m http.server`
  serving a mock `/tmp/sgweb/live.json`, `--screenshot` / `--dump-dom --enable-logging=stderr` for console errors.
  `tools/manual_shots.py` shows how to stub commands and fake data.
* Manual: edit `docs/manual_src.html`, run `python3 tools/make_manual.py` (needs Pillow); screenshots with `tools/manual_shots.py`.
* Conventions: notes are plain `.txt` in `docs/`; Python tools use only the standard library (except `ubi_reader`,
  `capstone`, `Pillow`); bump `mods/customer/mod/VERSION` only for a release build.
