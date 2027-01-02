# Custom Print Loop (CPL), Lookahead i kontrola osi Z

> **Wersja angielska (EN):** [`docs/custom_print_loop.md`](custom_print_loop.md)  
> **Plan architektoniczny:** [`docs/plans/plan_custom_print_loop_PL.md`](plans/plan_custom_print_loop_PL.md)  
> **Status:** Zaimplementowane i zweryfikowane na **6/6 targetach (`SG_HAS_CPL = 1`, 1 534/1 534 słów sygnatur)** oraz na realnych wydrukach z żywicy (`s4u12k_revB`).  
> **Stan domyślny:** **CPL** opt-in (`<csvdir>/CPL`), **tryby z ruszaniem osi Z (`Closed-Loop Z-Squish` + `Hybrid Z-Lift`) pozostają wyłącznie w kodzie/CLI (`<csvdir>/ZCTRL`, ukryte w WebGUI, domyślnie OFF)** do czasu dalszych testów. Przy `cpl off` drukarka działa w 100% identycznie jak przed zmianami.

---

## 1. Po co Custom Print Loop? (Problem → Rozwiązanie)

Wcześniej `libsgtap.so` sterował wydrukiem „z boku”, ścigając się wątkami pomocniczymi ze stockową maszyną stanów `chitu`:
- `sgwait.c` odpytywał `P + W_STATE == 2` z częstotliwością **20 Hz** (do 50 ms opóźnienia/jittera) i nadpisywał `P + W_WAIT` w RAM, aby skrócić czas czekania.
- `sgmx.c`, `sgefc.c`, `sgaw.c` oraz `sglumen_rt.c` polowały co 10 ms na `P + E_FLAG == 1` i wydłużały/zerowały `P + SG_PO_EXPO` w trakcie naświetlania, żeby `chitu` nie zgasiło UV podczas podmiany klatek multi-pass.
- `sgtilt.c` podmieniał wskaźnik `T_PROFPTR` z trybu Fast (`S2`) na Normal (`T_PROF`), aby własne prędkości tiltu działały też w trybie Fast.
- `sgzlift.c` nadpisywał `P + ZL_LIFTP` / `P + ZL_LSPD`, aby modyfikować podnoszenie osi Z.
- Geometria warstwy była znana dopiero pasywnie z `/dev/spidev0.0` w chwili wysyłki warstwy `N` na LCD.

**Custom Print Loop** zastępuje te obejścia **bezpośrednim, synchronicznym sterowaniem wewnątrz samej pętli FSM `chitu`** — bez przepisywania `chitu` i **bez patchowania sekcji `.text`**:
- Ekran dotykowy, SDCP v3 (`:3030`), Wi-Fi, homing, poziomowanie, strażnik ciał obcych, checkpoint Power-Loss (`save_print_state`) i asynchroniczne dekodowanie kolejnej warstwy pozostają w 100% stockowe.
- Algorytmy fizyki (Tilt Physics v2.1/v2.2, Dynamic Wait, EFC, Anti-Warp, Multi-Exposure) są matematycznie identyczne — zmienia się wyłącznie **warstwa wykonawcza (transport)** na deterministyczną.

---

## 2. Mechanizm: podmiana wskaźników FSM w RAM (zero patcha `.text`)

`chitu` przechowuje 13 deskryptorów stanów `fsm_state_t` na stercie wewnątrz struktury druku `P = *(uint32_t *)SG_PPTR`. Każdy slot zawiera wyrównany, zapisywalny 32-bitowy wskaźnik handlera (`+0x04`):

| Slot w `P` | Stan | Offset wskaźnika | Stock handler (`s4u12k_revB`) | Rola CPL |
|---|---|---|---|---|
| `P + 0x4c` | `PROBE` | `P + 0x50` (`SG_FSM_PROBE_OFF`) | `0x73f70` | Deweloperski bypass Dry-Run (`cpl dryskip 1` + `DRYRUN`) |
| `P + 0x5c` | `LEVEL` | `P + 0x60` (`SG_FSM_LEVEL_OFF`) | `0x73e08` | Deweloperski bypass Dry-Run (`cpl dryskip 1` + `DRYRUN`) |
| `P + 0x8c` | `STAGE1` | `P + 0x90` (`SG_FSM_S1_OFF`) | `0x76198` | Opcjonalny Z-Squish 40 Hz w zamkniętej pętli (`zctrl`) |
| `P + 0x9c` | `STAGE2` | `P + 0xa0` (`SG_FSM_S2_OFF`) | `0x770c0` | Dynamic Wait 40+ Hz + natywny 1/N-pass LCD i UV |
| `P + 0xac` | `STAGE3` | `P + 0xb0` (`SG_FSM_S3_OFF`) | `0x730ac` | Bezpośredni Tilt Peel + równoległy/sekwencyjny Hybrydowy Z-Lift |

**Dlaczego podmiana wskaźników w RAM zamiast patchowania `.text`:**
- Zero `mprotect`, zero modyfikacji instrukcji, zero czyszczenia cache instrukcji.
- Instalacja następuje wyłącznie po 100% weryfikacji `cpl_sig_target[]` (237/237 słów na `s4u12k_revB` w `tools/analysis/check_addrs.py`) i zgodności wskaźników ze stockiem.
- Natychmiastowy 1-liniowy powrót do stocka (`return orig(fsm, msg)`) dla kalibracji (`emode != -1`), nieobsługiwanych warstw 2-stopniowego Z-Liftu, `PAUSE`/`STOP` lub błędów.
- Bezpieczne odpinanie w locie (`cpl off`) wyłącznie w bezczynności `STAGE1`/`STAGE2`/`STAGE3` (nigdy w trakcie `WAIT`, `EXPO`, `DWELL` ani peelingu).

---

## 3. Co zmieniamy i dlaczego (podział na komponenty)

| Obszar | Pliki | Co zmieniamy | Dlaczego |
|---|---|---|---|
| **Lookahead 8 warstw** | `sglookahead.h`, `sglookahead_rt.c`, `sglookaheadtest.c` | Streamingowy pre-scanner (`.goo`, `.lumen` single/`MULTI_SECTOR`, `.ctb` v2/v3/v4 + XOR; czysty fallback SPI dla `.ctb` v5 AES `0x12fd0019` i SDK v5 `0x12fd0107`) do ring-buffera 16 warstw (`N..N+8`) z cechami 2.5D (`new_area_cm2`, `raft_exit_layer`, `SGLA_F_NECK_AHEAD`, `SGLA_F_OVERHANG_AHEAD`, `SGLA_F_CAV_PERSIST`). | Pozwala Tilt Physics, Dynamic Wait i Hybrydowemu Z-Liftowi przewidzieć wyjście z raftu, szyjki supportów, nawisy i ciągłe komory ssące z wyprzedzeniem zamiast reagować po skoku siły. Auto-bezpiecznik (`la_mismatch_n < 3`) wraca do SPI przy rozbieżności. |
| **Dynamic Wait 40+ Hz** | `sgwait.c`, `sgcpl.c`, `sgtap.c` | Dodano `sgwait_cpl_begin/step/finish()` wywoływane bezpośrednio z ticka `STAGE2` pod zewnętrznym mutexem `wc_lock` (resetowanym w `atfork_child()`); wydzielono `wait_tl_on_start()`, aby timelapse działał też przy `cpl on`; dodano guardy `!sgcpl_is_active()` w `wait_thread()` i zapisach `P + W_WAIT`. | Usuwa opóźnienie do 50 ms z wątku 20 Hz oraz eliminuje nadpisywanie `P + W_WAIT`, zachowując w 100% dotychczasową logikę Dynamic Wait, Resin Profiles, tarowania (`WT`), Squish Viscosity Index i timelapsa. |
| **Natywny Multi-Pass LCD+UV** | `sgcpl_fsm.h`, `sgcpl.c`, `sgmx.c`, `sgefc.c`, `sgtap.c` | Deterministyczny FSM `STAGE2` (`CPL_S2_WAIT -> CPL_S2_EXPO <-> CPL_S2_DWELL -> CPL_S2_DONE`), odświeżanie `plan_layer` na przejściu `WAIT -> EXPO` (czeka na `efc_swapping == 0` + 50 ms bufor przy `Wait=0`), pomiar `t_on` *po* `stream_pass`, `sgcpl_uv_dark()` utrzymujące `SG_PO_FLAG = 1` między pasami/w `DWELL`, filtr `cpl_swap_tid` w `sgtap.c` `write()` oraz guardy `!sgcpl_is_active()` w `sgmx.c`/`sgefc.c`. | Koniec wyścigu 10 ms i hakowania `P + SG_PO_EXPO` w trakcie naświetlania dla `.lumen MULTI_SECTOR` (`mp=1`), Multi-Exposure 4/6/8-zone (`mp=2`), Anti-Warp 2/3-pass z ciemnym `dwell_ms` (`mp=3`) i EFC 2-Stage (`mp=4`). Czas transferu SPI nie skraca ekspozycji, a utrzymanie `SG_PO_FLAG=1` eliminuje fałszywe klatki timelapsa między pasami. |
| **Natywna delegacja `STAGE3` + Hybrydowy Z-Lift** | `sgcpl.c`, `sgtilt.c`, `sgaddr.h` | `cpl_stage3_hook` uzbraja Hybrydowy Z-Lift natywnie przez `P + ZL_LIFTP` / `P + ZL_LSPD` (gdy `zctrl` Hybrid jest włączony i spełniony jest warunek) i deleguje wykonanie do stockowego `STAGE3` (`orig(fsm, msg)`) + `t_ops[3]` 100 Hz Tilt Physics, jednocześnie odwzorowując `P + SG_PO_S3_SUB` w `cpl_st.s3_phase` i blokując grzałkę 16K na podstawie prawdziwego `SG_AXIS_IDLE(0)` w `sgcpl_z_motion_active()`. | Zapewnia identyczne działanie peelingu w trybach Normal (`tmode=1`) i Fast (`tmode=0`) oraz natywny zapis `0x7ad68` bez duplikowania maszyny stanów, zachowuje blokadę grzałki PSU 144 W na 16K podczas Z-Liftu w `STAGE3` i podaje prawdziwy stan `cpl.s3` w telemetrii. |
| **Z-Squish 40 Hz w zamkniętej pętli** | `sgzctrl.h`, `sgcpl.c`, `sgzctrltest.c` | Opcjonalny (`zctrl`, domyślnie OFF) zjazd Z z limitem siły (`FAST -> CLOSED <-> HOLD -> SETTLE -> DONE`) w `STAGE1`. Zatrzymuje konkurujący ruch Z stocka na `ENTER`, czeka na powrót tiltu (`SG_AXIS_IDLE(1) && zc_tilt_is_zero()`), czyta prawdziwe `SG_AXIS_IDLE(0)`, na fallbacku dogrywa bezpieczny wolny zjazd na `z_tgt`, a na `SGZC_ABORT_FORCE` wysyła SDCP Pause + alert. | Ogranicza skoki ciśnienia Stefana i blooming przy lepkich żywicach, wymuszając 7 nieobejślanych barier bezpieczeństwa (ochrona szyby LCD, limit `SG_Z_MAX_MM - 2 mm`, interlok Z↔Tilt, sufit `1500 g` / `SG_MS_FOREIGN`, watchdog tensometru 500 ms, stan homingu/uzbrojenia, kasowanie luzu zawsze z góry w dół). |
| **Deweloperski bypass `PROBE`/`LEVEL`** | `sgcpl.c`, `sgaddr.h`, `sgwebd.tcl` | `cpl_probe_hook` i `cpl_level_hook` przechodzą od razu do `STAGE1` (`P + 0x8c`) przez `SG_FSM_TRANS`, gdy równocześnie aktywne są `cpl on`, `cpl dryskip 1` i `DRYRUN`. Całkowicie wycięte w buildach `SG_RELEASE_BUILD`. | Oszczędza 30–60 s na każdy test na sucho, bez żadnego ryzyka na normalnym wydruku z żywicą (potrójna blokada + brak w wydaniu produkcyjnym). |

### Ważne różnice w implementacji względem szkicu planu v1
1. **Przekazanie końca warstwy (`CPL_ACT_HANDOFF_STOCK_END`):** w trakcie wielopasowej ekspozycji `P + SG_PO_EXPO` nie jest już hakowane. Dopiero **po zakończeniu wszystkich pasów** (przy zgaszonym UV) `cpl_stage2_hook` wpisuje jednorazowo `HF(P + SG_PO_EXPO) = 0.0f` i woła `orig(fsm, msg)`, aby stockowe `STAGE2` wykonało dokładne rozliczenie czasu, zapis Power-Loss (`0x639cc`) i przejście do `STAGE3`. W `STAGE3` hook `cpl_stage3_hook` wpisuje cele Hybrydowego Z-Liftu natywnie w `P + ZL_LIFTP` / `P + ZL_LSPD` (pomijając warstwy z 2-stopniowym `ZL_LSPD2 > 0`) i zwraca `orig(fsm, msg)`, dzięki czemu stock sam wykonuje `layer++`, `PAUSING`, `STOPPING` na ostatniej warstwie oraz rejestrator `0x7ad68`.
2. **Wykorzystanie silnika 100 Hz Tilt Physics (`t_ops[3]`):** ponieważ `cpl_stage3_hook` deleguje wykonanie do stockowego `STAGE3` (które steruje osią 1 przez `t_ops[3]`), cały sprawdzony silnik 100 Hz Smart Peel / Dynamic Braking / Full Auto / `peel_log.csv` działa identycznie bez duplikacji kodu; `cpl_st.s3_phase` odwzorowuje `P + SG_PO_S3_SUB` na każdym `CPL_EV_TICK`, a `sgcpl_z_motion_active()` sprawdza na żywo `SG_AXIS_IDLE(0)` w trakcie aktywnego `STAGE3`.
3. **Komenda commit LCD na 16K:** `cpl_h_lcd_commit()` korzysta z makra `SG_LCD_COMMIT_CMD` (`8u` na raw-stream 12K/M5U; przy porcie 16K w Etapie 4 należy zweryfikować wartość `0x29`).

---

## 4. Zabezpieczenia i kill-switche

- **Bezpieczeństwo UV:**
  - Wspólna ścieżka czyszczenia (`sgcpl_safe_uv_off`) przy `STOP`, `EXIT`, przegrzaniu (`>= 65.0 °C`) i błędzie swapu SPI.
  - `cpl_h_uv_off()` weryfikuje `dsp_uv_duty_now() == 0` i awaryjnie wymusza `dsp_uvpwm(0)`.
  - `cpl_h_uv_on()` zapamiętuje `cpl_uv_duty0` na pasie 0 i odcina UV + generuje alert `cpl_pwm_mismatch`, jeśli kolejny pas ma inny PWM.
- **Bezpieczeństwo ruchu i osi Z:**
  - Watchdog ruchu 30 s (`CPL_S3_MOVE_TIMEOUT_MS`) w `CPL_S3_PEEL` i `CPL_S3_LIFT`.
  - Z-Squish wymaga tensometru `>= 20 Hz` (5 Hz UART wraca czysto do stocka), wymusza limit `min(1500 g, SG_MS_FOREIGN)` z SDCP Pause + alertem i gwarantuje bezpieczny zjazd do `z_tgt` przy fallbacku.
- **Kill-switche (utwórz plik i zrestartuj drukarkę):**
  - `/customer/mod/sgcpl_disable` — całkowicie wyłącza CPL (`live.json` `"cpl":null`).
  - `/customer/mod/sgzctrl_disable` — wyłącza Z-Squish i Hybrydowy Z-Lift przy zachowaniu CPL.
  - `/customer/mod/sgla_disable` — wyłącza lookahead z pliku (powrót do pasywnego SPI `sglayer.c`).

---

## 5. Komendy i telemetria

### Komendy (`/api/cmd` w `sgwebd.tcl` → `sgweb.c`)
- `cpl on` | `cpl off` | `cpl status` — włączenie/wyłączenie/status CPL (zapis w `<csvdir>/CPL`).
- `cpl dryskip 0|1` — deweloperski bypass `PROBE`/`LEVEL` (aktywny wyłącznie z `DRYRUN`; odrzucany w `SG_RELEASE_BUILD`).
- `zctrl off` | `zctrl status` | `zctrl SQUISH HYBRID [FCAP CUSHION HLIFT]` — konfiguracja Z-Squish (`0|1`), Hybrydowego Z-Liftu (`0|1`), `fcap` (`200..1200 g`), `cushion` (`0.20..1.50 mm`), `hlift` (`1.0..6.0 mm`), zapis w `<csvdir>/ZCTRL`.

### Pola w `live.json`
- `"cpl"`: `{on, hook, ph, s3, mp, l, w_ms, done, pass, peel, fb, ab, err, zc:{ok, sq, hyb, fcap, cush, hlift, ph, done, hyb_n, stops, ab}}`
  - `mp`: `0=stock 1-pass`, `1=.lumen MULTI_SECTOR`, `2=Multi-Exposure`, `3=Anti-Warp`, `4=EFC 2-Stage`
  - `err`: `0=ok`, `1=plan`, `2=stream`, `3=overheat`, `4=stop`, `5=s3_timeout`
- `"la"`: `{src, act, cur, scan, tot, ahead, fl, re, chk, mdcm2, mdym, mis, used}`

---

## 6. Obsługa targetów, testy na żywicy i wnioski

- **Zportowane targety:** **6/6** (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`, `SG_HAS_CPL = 1`, `1 534/1 534` słów sygnatur w `tools/analysis/check_addrs.py`). Na 16K ruch Z w CPL dodatkowo blokuje grzałkę kuwety (`sgcpl_z_motion_active()` → `peel_phase`).
- **Testy hostowe ASan/UBSan:** `sgcpltest` (6/6), `sgzctrltest` (5/5), `sgautotest`, `sglookaheadtest` (7/7), `tools/test_diag_redaction.py` (1/1).
- **Realne wydruki z żywicy (`s4u12k_revB`, 40 Hz):**
  1. **`3DWorkSLACalibrationTest.goo`** (195 warstw, `CPL ON`, `zctrl OFF`, `auto:Fast`): `done=195/195`, `la chk=195/195 mdcm2=0.0`, `195/195 settled`, `fb=0, ab=0, err=0`.
  2. **`suction_cup_40x40x12mm.lumen`** (240 warstw @ 50 µm, `1.18 h`, `CPL ON`, `Hybrid Z-Lift ON 3.0 mm`, `Z-Squish ON 600 g`, Normal): `done=240/240`, `pass=240`, `peel=230`, `la chk=240/240 mdcm2=0.00 mis=0`, `240/240 settled`, dokładność osi Z po 230× Hybrid Lift + 229× Z-Squish: **`p99_err = 0.00 µm`, `max_err = 0.60 µm`**, `stops=0, ab=0, err=0`.
- **Wnioski dotyczące trybów z ruchem osi Z (`Hybrid Z-Lift` / `Z-Squish`) — na razie tylko w kodzie:**
  - **Brak skrócenia czasu druku:** mimo wyraźnego spadku siły docisku (baza `7.1 kg → 2.2 kg` / `−69%`, ścianki przyssawki `~1.0 kg`), sam ruch Z-Lift + powrót Z-Squish dokłada ok. **`+4.5 s/warstwę`** (`~6.1 s/warstwę` łącznego ruchu Z+Tilt vs `~1.5 s/warstwę` dla samego Tiltu).
  - **Zbyt czułe progi wyzwalania dla ogólnego użytku:** obecny próg `prev_peel_peak_g >= 3500 g` / `suction == 1` wyzwoliłby się na **84.2% warstw** dużego wydruku (`DD_Pumpkin_Lychee`: `3 128 / 3 716` warstw, `+1 h 44 min` narzutu).
  - **Decyzja:** rdzeń **CPL** (40 Hz Dynamic Wait, natywny multi-pass, Lookahead 2.5D, interlok `|tdeg| > 2°` przed UV) jest stabilny i gotowy, natomiast **Z-Squish i Hybrid Z-Lift wymagają dalszych testów jakościowych A/B i zaostrzenia progów (np. `>= 8–9 kg` / trwała komora ssąca)** — dlatego na razie **zostają wyłącznie w kodzie/CLI (`zctrl`) i są ukryte w WebGUI**.
