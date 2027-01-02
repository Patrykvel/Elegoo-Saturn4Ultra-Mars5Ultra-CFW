**Język:** [English *(primary)*](plan_tilt_physics_v2.2.md) · Polski

# Plan: Tilt Physics v2.2 — Lepkość niezależna od geometrii, telemetria i kalibracja wielożywicowa

**Status:** Ukończony (Etapy 0–4 zweryfikowane na żywo na `s4u12k_revB` i `s4u16k_revB` + dotrenowany ML Tilt Sim Lab)  
**Poprzednik:** [plan_tilt_physics_v2.1_PL.md](plan_tilt_physics_v2.1_PL.md) · **Centrum wiedzy:** [tilt_physics_notes_PL.md](../tilt_physics_notes_PL.md) · **Baza logów:** [tilt_log_cases_PL.md](../tilt_log_cases_PL.md)

---

## 1. Motywacja i kontekst

Tilt Physics v2.1 zrealizowało cele szybkości, bezpieczeństwa i bloomingu na `s4u12k_revB` (`−9,5%` czasu po korekcie ekspozycji na `DD_Pumpkin_Lychee`, `0` `WAIT_MAX`, `0` `LOW_Z_FAST_RETURN`, `0` `pull_guard`, `brake_dist = 1,90°`).  
Zostały **3 konkretne obszary**, których nie warto stroić „w ciemno” przed zebraniem logów z rzadszej żywicy oraz Mars 5 Ultra:

1. **Zależność `t_tail` od wielkości wyspy (`max_isl_cm2`) w `sgauto_update_viscosity()` (`Z >= 5 mm`):**  
   Z prawa Stefana ($\tau \propto \eta R^4 / (k h^3)$) czas połowicznego zaniku `t_tail` rośnie wraz z promieniem wyspy $R$. Obecnie `v_t = 0.55 + t_tail / 420.0` traktuje tak samo lity klocek `20 cm²` i ściankę `1,5 cm²`, więc **ta sama żywica** wypada jako „gęstsza” na dużych przekrojach.
2. **Brak kolumny `visc_idx` w `peel_log.csv`:**  
   `visc_idx` / `visc_cls` / `visc_tail_ms` widać na żywo w `/api/status` i WebGUI, ale nie są zapisywane warstwa po warstwie w `peel_log.csv`, co utrudnia analizę spadku lepkości przy nagrzewaniu kuwety bez odtwarzania w symulatorze SIL.
3. **Wykorzystanie czystego `SGCURVE_F_CHATTER` i weryfikacja Mars 5 Ultra na żywo:**  
   Po poprawce symetrycznej (`2 * min(|df1|, |df2|)`) fałszywe alarmy `chatter_g` spadły z `300 → 3` na `DD_Pumpkin`. Możemy bezpiecznie ocenić łagodne zwalnianie przy kolejnych prawdziwych warstwach `chatter`, a także potwierdzić telemetrię M5U (`SG_PEEL_PEAKMIN = 180 g`, `sq_scale = 0,625`).

---

## 2. Planowane pakiety prac

### 2.1 Telemetria lepkości per warstwa (`sglog.c`, `peel_log.csv`, Telemetry Studio)
- Dopisać kolumny `visc_idx` (float, 2 miejsca po przecinku) i `visc_tail_ms` (int) na końcu nagłówka `peel_log.csv` (z pełną kompatybilnością wsteczną dla starszych parserów i Tilt Sim Lab).
- Dodać opcjonalny ślad `visc_idx` w Telemetry Studio (`mods/src/www/js/`), aby widzieć rozrzedzanie żywicy w miarę nagrzewania kuwety.
- Zaktualizować Tilt Sim Lab (`sim/io.py`) pod odczyt nowych kolumn.

### 2.2 Normalizacja estymatora lepkości względem geometrii (`sgauto.h`)
- **Warunek wstępny (dane Etapu 0):** zebrać 2–3 pełne logi z tej samej drukarki na żywicach o wyraźnie różnej lepkości:
  - **Rzadka / szybka żywica** (np. wodnozmywalna lub rzadka ABS-like @ 25–30 °C),
  - **Żywica standardowa** (świeża ABS-like / 8K),
  - **Gęsta żywica** (istniejące logi `Anycubic ECO` / `KorokDiorama`).
- Dopasować współczynnik normalizacji $f(A_{\text{isl}})$ dla `t_tail` w korpusie (`Z >= 5 mm`) z klamrami bezpieczeństwa (bez wzmacniania drobnych podpór `< 1,0 cm²` i bez zaniżania dużych monolitów):
  - Cel: `visc_idx` utrzymuje się w pasmie `±0,10` przy przejściu ze ścianek `2 cm²` na lite przekroje `20 cm²` przy stałej temperaturze żywicy.
- Zachować ochronę `t_tail_censored` (`>= 800 ms`) i skalowanie `sgauto_sq_scale()` (`1,0` S4U / `0,625` M5U).

### 2.3 Łagodne zwalnianie przy kolejnych warstwach `SGCURVE_F_CHATTER` (`sgcurve.h`, `sgdl.c`, `sgtilt.c`)
- Po wyeliminowaniu artefaktów narożnikowych sprawdzić, czy `>= 2` kolejne warstwy z `SGCURVE_F_CHATTER` powinny lekko obniżyć `S1` (np. `× 0,90`, nie poniżej `static_floor`) obok obecnego `ramp_hold = 2`.
- Potwierdzić zero fałszywych zadziałań na `DD_Pumpkin v2.1`, `auto_mode_test`, `Aaliyah` oraz szybszą ochronę na `KorokDiorama`.

### 2.4 Weryfikacja Mars 5 Ultra (`m5u_*`) na żywych logach
- Przeanalizować pierwsze pełne logi `peel_log.csv` z `m5u_revA/B` na v2.1 (`v1.5.7+`):
  - potwierdzić próg `SG_PEEL_PEAKMIN = 180 g` na rzadkiej i gęstej żywicy,
  - potwierdzić działanie `sq_scale = 0,625` (Low-Z Stefan guard oraz bramki lepkości `500/200 g`),
  - potwierdzić, że `SP_BRAKE_DEFF_INIT = 1400 deg/s²` usuwa zbyt wczesne hamowanie na `L51`.

### 2.5 Opcjonalnie: zewnętrzny raport „soft brake”
- Jeśli pojawią się zewnętrzne logi (`start_ds, s2_cmd_ds, gate_deg, brake_deg, stop_deg, tilt_reason`) pokazujące dobieg `> 5°`, zweryfikować opóźnienie czujnika `5 Hz`, adaptację `SP_BRAKE_DEFF` i przejście `S2`.

---

## 3. Bramki walidacji (obowiązkowe przed wydaniem)

- [x] **Etap 0 (częściowo) — Sparowane wieże wielożywicowe:** zebrano parowane logi `visc_cal_tower_v22.stl` (`50 µm`, `Balanced`) na `s4u12k_revB` (`Anycubic ECO` `200–300 mPa·s` vs `Phrozen Aqua Hyperfine` `300–350 mPa·s`) i dopisano Przypadek #6 do [tilt_log_cases.md](../tilt_log_cases.md) / [tilt_log_cases_PL.md](../tilt_log_cases_PL.md); log z gęstej żywicy na `s4u16k_revB` w toku, log z M5U z community.
- [x] **Etap 1 — Telemetria (`peel_log.csv`):** dodano kolumny `visc_idx` / `visc_tail_ms` (`peel_log.csv` + sesyjny CSV `peel_visc_idx`/`peel_visc_tail_ms`), opcjonalny wykres `Viscosity` i wiersz w inspektorze Telemetry Studio oraz ingest w `log_audit.py` i Tilt Sim Lab (`replay_cal.py`); zweryfikowano build ARM `s4u12k_revB` (`AA=1`), `check_www.sh`, `test_log_audit.py` i `make test` w Tilt Sim Lab.
- [x] **Etap 2 — Estymator lepkości niezależny od geometrii (`sgauto.h`, `sgtilt.c`, `sgautotest.c`):** wdrożono `sgauto_update_viscosity_ex(..., chord_mm)` oparte o hydrauliczną długość drenażu `d_eff = min(chord_mm, sqrt(100 * max_isl_cm2))`, kwadraturową referencję `t_ref = sqrt(170² + (0,41 * d_eff²)²)`, osłonę progu w dół (`visc_deff_env`) i blokadę fałszywego „Thin” na małych wyspach; skok `20 → 12 cm²` zredukowany do `−0,01` (ECO) / `+0,02` (Hyperfine), pełny `8c` (`2,09 → 0,94`), drążony `DD_Pumpkin` (`0,87`) i drobny `auto_mode` (`1,16`) wszystkie w `Normal`; przeszły testy ASan/UBSan (`sgautotest` S4U+M5U, `sgcurvetest`, `sgdltest`, `sgpeeltest`) i build ARM `s4u12k_revB` (`AA=1`).
- [x] **Etap 3 — Bramka Tilt Sim Lab (Test A/B) i ocena `chatter`:** podłączono `chord_mm` w `tilt-sim-lab/csrc/sgtap_sil.c`; na wszystkich 7 scenariuszach (`DD_Pumpkin`, `Balanced`): `0` alertów `HIGH`, `0` `EARLY_STOP`, `0` `OVERLOAD_RUN`, czysta separacja lepkości (`thin 0,73×`, `calibrated 0,89×`, `std 0,99×`, `slow_gauge 1,06×`, `stretched_fep 1,10×`, `m5u 1,25×`, `viscous_cold 1,74×`), SIL replay `lim_mae = 0,0 g`, `make test` `21/21 PASS`; `SGCURVE_F_CHATTER` dało `0` trafień na 4 czystych logach v2.1, więc zostawiono istniejące `ramp_hold = 2`.
- [x] **Etap 4 — Druk weryfikacyjny 1:1, parzystość CPL, ML i dokumentacja:** zweryfikowano na żywo na `s4u16k_revB` (`Conjure Sculpt Beige`, `40 µm`, `35 °C`, `Balanced`, `600` warstw: `visc_idx = 1,93–2,08× [Heavy]` na `20 → 12 cm²`, stabilne `2,04×` przez `275` warstw małych wysp, hamowanie `RAMPMODE=1` med `0,30°` / max `1,20°`, grzanie przy wolnym peelu aktywne, `WAIT_MAX = 0`, `pull_guard = 0`, SIL replay `lim_eff_mae = 0,5 g`, `99,5%` zgodności powodów), potwierdzono parzystość `cpl on` ↔ `cpl off` na `s4u12k_revB` (`1,05–1,13×` vs `1,07–1,08×`), dotrenowano model ML 12K w Tilt Sim Lab (`9` sesji / `12 999` warstw, `5` grup) oraz zaktualizowano [tilt_log_cases_PL.md](../tilt_log_cases_PL.md) (Przypadek #7), [tilt_physics_notes_PL.md](../tilt_physics_notes_PL.md) i [STATUS.md](../../STATUS.md). *(Weryfikacja M5U na żywo pozostaje po stronie community.)*
