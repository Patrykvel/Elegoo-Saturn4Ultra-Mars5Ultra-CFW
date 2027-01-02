**Język:** [English *(primary)*](tilt_log_cases.md) · Polski

# Tilt Physics · Baza przypadków z logów (Tilt v2 + ML / symulator)

Zbiorczy dziennik realnych przypadków z logów (`session.csv` + `peel_log.csv`). Cel podwójny:
1. Zbieranie obserwacji przed zbiorczymi zmianami w kodzie Tilt v2 (bez ciągłego dłubania po jednym logu).
2. Budowa **etykietowanego zbioru okien warstw (ground truth)** i listy cech (*features*) pod przyszły model ML / symulator fizyki odrywania.

## Słownik etykiet (do późniejszego ML / symulatora)

| Etykieta | Znaczenie fizyczne | Typowe cechy w telemetrii |
|---|---|---|
| `low_z_fast_return` | Za szybki powrót `rv2` na niskim Z w lepkiej żywicy | `Z < 5 mm`, `rv2 >= 55 °/s`, `squish_g >= 3000 g` |
| `suction_cup` | Przyssawka / zamknięta komora w geometrii modelu | nagły skok `work_gdeg` (~2×) i `wait_s` (`> 10 s`), chwilowy spadek `peak_g` |
| `support_stretch` | Powolne rozciąganie / uginanie supportów przed zerwaniem | stałe `cm2`, `sep_deg` wyraźnie rośnie, `peak_g` jednocześnie spada |
| `partial_tear` | Częściowe oderwanie fragmentu / części supportów | nagły spadek `work_gdeg / cm2` (`WORK_DROP`), spadek `shape_r` (`< 75`), przeskok `sep_deg` |
| `support_chatter` | Drgania / wibracje wiotkich supportów przy za dużym `V1` | skok `chatter_g` (10–30× ponad własną bazę EMA), rosnące `start_ds` |
| `full_detachment` | Całkowite zerwanie elementu (zostaje w wannie) | załamanie `work_gdeg` (`-70..90%`), spadek `squish_g` niemal do zera, potem `DETACH_ALERT` |
| `dl_feedback_loop` | Niepożądana pętla: spadek `peak_g` po naderwaniu → rampa `V1` w górę | `peak_g < lim_eff` tuż po `WORK_DROP`/`SHAPE_SHIFT`, `start_ds` rośnie co warstwę |
| `deadband_stall` | Zamrożenie prędkości w martwej strefie DL mimo zapasu siły | `peak_g` w `[0,82..1,0] * lim_eff`, `start_ds` stoi poniżej bazy przy `chatter ≈ 0` |
| `multi_gate_cliff` | Nagły skok kąta zatrzymania przez próg `staggered_multi` | `MULTI_GATE` ~`74°` → `MIN_ANGLE` ~`50°` przy drobnej zmianie `ymax - max_island_ymax` |
| `dw_floor_bound` | Warstwa czeka dłużej niż rzeczywiste wyciszenie przez podłogę `dw_min`/`dw_win` | `wait_s ≤ dw_min + 0,25 s`, `t_tail` znacznie krótszy niż `wait_s` |
| `speed_pinned` | Prędkość przyklejona do minimum przez zbyt niski limit lub brak `snap` | `start_ds ≤ 12°/s` na większości korpusu, `lift` dominuje całkowity czas |

---

## Przypadek #1 · `20261229_212341_KorokDiorama-figures`

- **Sprzęt / soft:** `s4u16k_revB` (`16K Rev B V1.5.7B`), CFW `v1.5.4`, Full Auto `Balanced` (`400 g/cm²`), `40 µm`, 2942 warstwy (`Zmax = 117,7 mm`).
- **Żywica / proces:** `Conjure Sculpt Beige` (bardzo gęsta), grzanie stabilne `35,1 °C` (mediana), ekspozycja `1,90 s` (override z `2,00 s` w pliku), `wait` wzorowy (`settled` 2941/2942, med `1,4 s`).
- **Wynik fizyczny:** częściowe zerwanie lewej części wydruku (puste supporty na kamerze), środek wydrukował się dalej.

### Etykietowane okna warstw (ground truth)

| Warstwy | Z [mm] | Etykieta | Kluczowe liczby z logu |
|---|---|---|---|
| `L38–L48` | `1,5–1,9` | `low_z_fast_return` | `rv2 >= 55 °/s` przy `squish_g >= 3000 g` mimo `35 °C` |
| `L718–L720` | `28,7–28,8` | `suction_cup` | `work_gdeg` `22 980 → 47 002`, `wait_s` `1,7 → 13,7 s`, `squish_g` `469 → 1353 g` (powtarzalne też w próbie `142819`) |
| `L1560–L1711` | `62,4–68,4` | `support_stretch` | stałe `cm2 = 8,1–8,4 cm²` (`isl = 2,6–2,8 cm²`), `start_ds = 10,0 °/s`, a mimo to `peak_g` `4180 → 2071 g` i `sep_deg` `15,5° → 37,2°` |
| `L1712–L1713` | `68,5` | `partial_tear` | `work_gdeg` `49 268 → 18 767` (`-62%`), `shape_r` `100 → 74`, `sep_deg` skok z `37,2°` na `15,7°` |
| `L1706–L1765` | `68,2–70,6` | `dl_feedback_loop` | `peak_g < lim_eff (2620 g)` po naderwaniu → `start_ds` rozpędzone z `10,8` do `66,0 °/s` (+8%/warstwę) |
| `L1728–L1825` | `69,1–73,0` | `support_chatter` | 102 warstwy z `chatter_g = 11–36,4 g` (baza na `10 °/s`: `0,0–1,1 g`); flaga `SGCURVE_F_CHATTER` nie odpaliła ani razu (próg `264 g`) |
| `L1820–L1845` | `72,8–73,8` | `full_detachment` | przy `66 °/s`: `sep_deg` `27° → 48,1°` (L1835), na L1844–1845 `work_gdeg` `35 835 → 7096 → 4130` (`-88%`), `squish_g` `250 → 21 → 5 g` |
| `L2796–L2942` | `111,8–117,7` | `detach_alert` | `DETACH_ALERT` (147 warstw, `peak_g` `~1–320 g`, `nopeel`) |

### Kandydaci do Tilt v2 i cechy (features) do ML
1. **Blokada rampy V1 po `WORK_DROP` / `SHAPE_SHIFT` ([sgdl.c](../mods/src/sgtap/sgdl.c)):** w `dl_ctl_update_auto_ex()` przy stabilnym `cm2` nie robić `c->f *= ramp`, gdy `sgcurve.h` zgłosiło spadek pracy lub zmianę kształtu.
2. **Skalibrowany próg `SGCURVE_F_CHATTER` ([sgcurve.h](../mods/src/sgtap/sgcurve.h)):** zamiast `max(90 g, 0,12 * peak_g)` (nierealne `264 g` średniego `|d2|`), użyć skali relatywnej do własnego EMA `chatter_g` lub ~`0,8–1,5% peak_g` (podłoga ~`12–15 g`), żeby istniejący `wave_chat_lvl` w [sgauto.h](../mods/src/sgtap/sgauto.h) zadziałał.
3. **Cecha wyprzedzająca `d(sep_deg)/dL` vs `d(peak_g)/dL` przy stałym `cm2`:** w tym logu ujemna korelacja (kąt rośnie, szczyt siły spada przy stałym polu) zapowiadała zerwanie **150 warstw wcześniej** niż `WORK_DROP` — świetna cecha zarówno pod prostą regułę hamującą V1, jak i wejście do klasyfikatora ML.
4. **Return S2 na niskim Z:** potwierdza potrzebę łagodniejszej rampy `rv2` na `Z < 5 mm` w gęstej żywicy.

---

## Przypadek #2 · `20261230_211555_auto_mode_test` vs `20261229_173941_auto_mode_test`

- **Sprzęt / soft:** `s4u12k_revB` (`12K Rev B V1.5.4B`, 40 Hz), `20261230_211555` na **`v1.5.6` (nowa FEP)** vs `20261229_173941` (testowy build v2, stara FEP), Full Auto `Fast`, `35 µm`, 1634 warstwy (`Zmax = 57,2 mm`).
- **Żywica / wynik:** `Elegoo 8K ABS-Like 3.0` (`visc_idx = 0,77x` [Thin], stała `0,78x → 0,76x`); pełny poprawny wydruk (`1604/1604` skrócone warstwy korpusu, `0` fałszywych przyssawek, `0` `pull_guard`).

### Kluczowe porównanie 1:1 i okna warstw

| Etykieta / metryka | `29.12` (stara FEP, test v2) | `30.12` (nowa FEP, `v1.5.6`) | Wniosek |
|---|---:|---:|---|
| Czas całkowity / `lift` / `wait` | `122,7` / `22,4` / `26,9 min` | **`130,1`** / `22,1` / **`34,9 min`** | `+8,0 min` z `wait` (`+5,48 min` na samych `L1–30`) |
| `peak_g` med / p90 | `1495` / `3807 g` | **`1245`** / **`2809 g`** | Nowa FEP obniżyła siłę o `−17%` / `−26%` |
| `sep_deg` / `stop_deg` med | `27,2°` / `53,3°` | **`24,6°`** / **`50,9°`** | Szybsze oderwanie o `−2,6°` |
| `low_z_fast_return` | `L40–58` (15 w.) | **`L39–53`** (15 w.) | Powtarza się `rv2 >= 55°/s` przy `squish >= 3000 g` |
| `dw_floor_bound` | — | **`975/1603` (61%) `≤ 0,75 s`** | `t_tail = 140 ms`, a podłoga `DW` trzyma `0,5–0,7 s` |

- **Zależność siły od prędkości (`28.12` vs `29.12`, obie stara FEP, `n=721`):** `60,8 → 100°/s` podniosło `peak_g` o `+22,5%` ($\alpha \approx 0,40$); przełączanie profili na `L1150–1170` (`50 → 100°/s`) dało ~`+10%`.

---

## Przypadek #3 · `20261230_235334_DD_Pumpkin_Lychee` (pełny druk `L1–L3728`)

- **Sprzęt / soft:** `s4u12k_revB`, CFW `v1.5.6`, Full Auto `Fast` (nie przełączany w trakcie), `35 µm`, `3728` warstw (`Zmax = 130,5 mm`), **`5,80 h`**, nowa FEP (w pliku `RESIN` figuruje `Elegoo 8k ABS-Like 3.0 clay` — w rzeczywistości **stara ~5-letnia `Anycubic ECO UV Resin`**).
- **Lepkość i adhezja:** `Early (L≤50)`: `t_tail = 1464 ms`, `r500 = 0,60`, `squish_p90 = 5161 g`; `Clean Body (Z≥5 mm, n=2534)`: **`visc_idx = 0,88x [Normal]`**, `t_tail = 200 ms`, `r500 = 0,05`, `wait = 1,6 s`; trend **`1,00x → 0,85x` (−0,15, rzednięcie z temperaturą)** (`MidZ 5–15 mm`: `tTail = 371 ms`, `r500 = 0,19`, `vSlw = 125` → `High 40–80 mm`: `tTail = 167 ms`, `r500 = 0,02`, `vSlw = 0`).
- **Wynik telemetrii (`L1–L3728`):** `wait` med `1,3 s` / p90 `2,1 s` / max `45,0 s` (`settled: 3720`, `max: 8`), `peak` med `4575 g` / p95 `7002 g` / max `13 842 g`, `Sep = 29,8°`, `short = 100%` (zysk `88°`), `pull_guard = 0`, `SUC_GUARD = 0`, `V1 = 100°/s` na `3232` w. (`< 40°/s` na `204` w.).

### Etykietowane okna warstw (`L1–L3728`)

| Warstwy | Etykieta | Kluczowe liczby z logu |
|---|---|---|
| `L16–L29` | `WAIT_MAX` (8 w.) | `Max wait = 45 s` mimo czystych podpór (`isl = 0,1 cm²`); na `L25` `sq = 4934 g`, realny spadek do `−13 g/s` po `30 s` |
| `L44–L56` | `low_z_fast_return` | 11 w. z `rv2 >= 55°/s` i `squish >= 3000 g` na `Z < 5 mm` (`HIGH_SQUISH >= 3500 g`: 50 w., max `6487 g` na `L2`) |
| `L16–L158` | post-raft climb stall | `S1` uwięzione na `22–29°/s` (< `static_floor = 40°/s`) przy `peak_g = 4,2–4,7 kg` na `8,2 cm²` |
| `L351–L463` | `deadband_stall` | `S1` zamrożone na `78,5°/s` przez `113` w. przy `peak_g = 6,6–7,1 kg < 8,0 kg`, `chatter = 0–2 g` |
| `L185–L3197` | `multi_gate_cliff` | **`1236` w.** z `MULTI_GATE` (`MIN_ANGLE: 2436`, `FOLLOW: 40`, `RAFT: 15`, `AUTO_SLOW_GATE: 1`); uskok `L666→L667` (`75,6° → 50,3°`) |
| `L63+` | `chatter_g >= 14 g` | `389` w. (`max = 106,7 g`, np. `L63: 20,7`, `L66: 32,2 g`) przy `pull_guard = 0` — zweryfikować czułość nowego progu `SGCURVE_F_CHATTER` w Teście A/B |

---

## Przypadek #4 · `20261229_111813_Aaliyah_and_Oliver_Plate_1`

- **Sprzęt / soft:** `s4u16k_revB` (społecznościowy bundle `/api/diag`, `40 Hz`), CFW `v1.5.4` **Manual defaults** (`auto.on = 0`), `50 µm`, 2977 warstw (`148,8 mm`).
- **Czas / objaw:** **`11,09 h`** vs `~7 h` na stockowym Saturnie.
- **Okno / przyczyna (`speed_pinned`):** `cap = 2000 g`, `target = 1500 g`, `floor = 20% (10°/s)` vs `peak_g` med `2299 g` / p95 `4432 g` / max `11 666 g`; `snap = 0` i `ymax = 1,00` (`stop_deg` med `88,6°`) przykleiły `rel_v1` do `10–12°/s` na **`1756 / 2951` warstw** (`lift = 5,69 h`), a stare `WAIT` (`dw_min = 1,0 s / dw_win = 1,0 s`) dołożyło `150,8 min` fazy `wait`.
- **Symulacja `v1.5.5+` Full Auto:** `Balanced` → `V1` med `80°/s`, `≤12°/s`: `83` w., `~6,0–6,5 h`; `Fast` → `100°/s`, `≤12°/s`: `3` w., `~5,5–5,9 h`, `0` naruszeń przyssawki.

---

## Przypadek #5 · `20261231_161226_DD_Pumpkin_Lychee` (`v2.1` + unified auto angle, 1:1 vs Przypadek #3)

- **Sprzęt / soft:** `s4u12k_revB` (40 Hz), CFW `v1.5.6` + **Tilt Physics v2.1** + *unified auto angle*, Full Auto `Fast` (`128°/s`, `640 g/cm²`, `lim_max = 10 kg`), `35 µm`, nowa FEP, żywica **`Anycubic ECO UV Resin`** (gęsta żywica testowa, `expo_set = 2,1 s` vs `2,0 s` w Przypadku #3).
- **Sklejony log:** `3721` warstw (`L1–L548` z `20261231_161226` + wznowienie `boot19` `L556–L3728`; brak `7` warstw z przerwy gniazdka ≈ `0,8 min`).
- **Porównanie 1:1 vs Przypadek #3 (`v2.0`):**

| Metryka | `v2.0` (Przypadek #3) | **`v2.1`** (Przypadek #5) | Różnica |
|---|---:|---:|---:|
| **Czas łączny (peel span)** | `344,7 min` (`5,74 h`) | **`318,3 min` (`5,30 h`)** | **`−26,4 min` (`−7,7%`)** *(po normalizacji ekspozycji `+6,3 min`: **`~−32,6 min` / `−9,5%`**)* |
| **Fazy: `wait` / `lift` / `exposure`** | `163,1 / 47,8 / 126,4 min` | **`138,9 / 40,1 / 132,7 min`** | `wait −24,2 m` (`−14,8%`), `lift −7,7 m` (`−16,1%`), `expo +6,3 m` |
| **Czysty `wait_s` (całość / med korpus)** | `110,5 min` / `1,30 s` | **`91,8 min` / `1,05 s`** | `−18,7 min` / `−19%` |
| **Low-Z podpory `L15–50` / `WAIT_MAX`** | `788 s` (`13,14 min`) / **`8×`** | **`458 s` (`7,64 min`) / `0×`** | **`−42%`**, max `25,7 s` |
| **`LOW_Z_FAST_RETURN` / `HIGH_SQUISH ≥3500 g`** | **`11`** / `50` | **`0`** / **`40`** | Low-Z Stefan guard wyeliminował wszystkie `11` |
| **Post-raft climb `L16–158` (`start_ds` med)** | `26,8°/s` (`<40°/s: 143`) | **`51,2°/s`** (`<40°/s: 35`) | Zator po rafcie usunięty |
| **Deadband `L351–463` (`start_ds` med)** | `78,5°/s` (`max 91,5`) | **`128,0°/s`** (`max 128,0`) | Martwa strefa usunięta |
| **Hamowanie (`stop_deg − brake_deg`)** | `1,20°` (`p95 1,30°`) | **`1,90°`** (`p95 2,00°`, `max 2,60°`) | Pewne zatrzymanie TMC5130 przy `128°/s` |
| **Unified auto angle & `MULTI_GATE`** | `gate 51,0°` / `MG: 1236` | **`gate 62,0°`** / `AUTO_ANGLE: 946`, `MG: 1074` | `770/1074` ma 2. wyspę `≥ 4,0 cm²`; tylko `19` `< 2,5 cm²` (`minor_tail` działa) |
| **Bezpieczeństwo** | `pull_guard=0`, `suc≥2=0` | **`pull_guard=0`**, `suc≥2=0`, `WD=0`, `SS=0`, `det=0` | Czysto |
| **Lepkość (`log_audit.py`)** | `Early t_tail 1464 ms` / `Body 0,88x` (`1,00→0,85x`) | **`Early t_tail 1457 ms` / `Body 0,82x`** (`0,97→0,79x`) | `squish_p90` start `5161 → 5468 g` (gęstsza mieszanka) |

- **Nowe znalezisko (`sgcurve.h` — błąd narożnika w `chatter_g`):** w logu padły `264` flagi `SGCURVE_F_CHATTER` (`L113..L3681`, np. `L457 = 69,4 g` na zupełnie gładkiej krzywej), ponieważ `|df2 - df1|` liczy ostry spadek po oderwaniu uderzający w płaskie dno (`+2..16 g`) jako pełną amplitudę odwrócenia. Test offline z symetryczną miarą `2 * min(|df1|, |df2|)` zbija fałszywe trafienia `curve_bins` z **`300 → 3`** (`L457`: `74,5 → 0,6 g`, syntetyczny narożnik dna `79,9 → 1,7 g`), zachowując pełną czułość na prawdziwe drgania (syntetyczny zig-zag typu `Korok` = `31,8 g`, realne `L202–203` = `38,9–43,7 g`).
- **Symulacja Tilt Sim Lab (po rekalibracji: `7` sesji, `12 124` warstw):** SIL replay `lim_eff_body_mae = 12,8 g`, `start_ds_mae = 5,08°/s`. Na wszystkich scenariuszach fizycznych (`calibrated`, `thin`, `std`, `viscous_cold`, `stretched_fep`, `slow_gauge`) **`0` `EARLY_STOP`** i **`0` `OVERLOAD_RUN`** (`DD_Pumpkin Delicate −80,7 m`, `Balanced −5,4 m`, `Fast −9,9 m`).

---

## Przypadek #6 · Sparowane wieże kalibracji lepkości (`visc_cal_tower_v22.stl`, `s4u12k_revB`)

- **Sprzęt / soft:** `s4u12k_revB` (`37 Hz`), CFW `v1.5.7` + Tilt Physics v2.2 Etap 1 (`peel_log.csv` `visc_idx`/`visc_tail_ms`), Full Auto `Balanced` (`cpl off`), `50 µm` (`480` warstw, `50 × 50 × 24 mm`, 6 stref: `25 → 20 → 12 → 4×2 → 1×2 → 0,5 cm²`), płasko na stole.
- **Żywice (TDS @ 25 °C):**
  - **`Anycubic ECO / Plant-Based`** (`20270101_024721`, `200–300 mPa·s`)
  - **`Phrozen Aqua Hyperfine Purple`** (`20270101_154820`, `300–350 mPa·s`)

| Strefa (`max_isl` / `chord`) | ECO `t_tail` / `r500` | Hyperfine `t_tail` / `r500` | Stosunek (`Hyp/ECO`) | v2.1 `visc_idx` (`ECO / Hyp`) | **v2.2 `visc_idx` (`ECO / Hyp`)** |
|---|---:|---:|---:|---:|---:|
| **Z0 Low-Z** (`25 cm²` / `50 mm`) | `1052 ms` / `0,46` | `1100 ms` / `0,47` | `1,05×` | `1,27 / 1,33` | **`0,97 / 1,01`** |
| **Z1 Mono** (`20 cm²` / `44,7 mm`) | `859 ms` / `0,41` | `969 ms` / `0,45` | `1,13×` | `2,31 / 2,36` *(fałszywe Heavy!)* | **`1,00 / 1,07`** |
| **Z2 Mono** (`12 cm²` / `34,7 mm`) | `438 ms` / `0,23` | `516 ms` / `0,27` | `1,18×` | `1,52 / 1,69` | **`0,98 / 1,08`** *(skok `−0,01 / +0,02`!)* |
| **Z3 4×2** (`2 cm²` / `14,2 mm`) | `0 ms` *(bug)* / `0,00` | *(próg L262)* | — | `0,58 / 1,55` *(fałszywe Thin!)* | **`0,86 / 0,93`** *(stabilne)* |

- **Kluczowe wnioski (wdrożone w Tilt Physics v2.2 Etap 2):**
  1. **Drenaż skaluje się z kwadratem cięciwy hydraulicznej (`d_eff²`), a nie samym `max_isl_cm2`:** bezpośrednio na progu `20 → 12 cm²` (`L165–180` vs `L185–200`, stała temperatura) `t_tail` spadło o **`1,709×` (ECO)** i **`1,678×` (Hyperfine)** — idealnie zgodnie z `(44,7 / 34,7)² = 1,659×`. Zestawienie drążonego `DD_Pumpkin` (`max_isl = 18,2 cm²`, `chord = 8,0 mm`, `t_tail = 179 ms`) z pełnym `8c` (`max_isl = 20,2 cm²`, `chord = 45,0 mm`, `t_tail = 798 ms`) pokazało, że `d_eff = min(chord_mm, sqrt(100 * max_isl_cm2))` z kwadraturową referencją `t_ref = sqrt(170² + (0,41 * d_eff²)²)` ujednolica pełne monolity i cienkościenne modele drążone.
  2. **Błąd fałszywego „Thin” na małych wyspach:** w ECO Z3 (`4×2 cm²`) `squish = 380 g >= 250 g` spływał poniżej `15 g` w `< 0,3 s`, przez co `sgauto_wait_tail_ms_ex()` zwracało `0,0 ms` i zbijało `visc_idx` do `0,58×` [Thin]. Bramka dla `d_eff < 18 mm || max_isl < 5 cm²` usuwa to zapadanie się.
  3. **Przejście przez próg w dół (`L262`):** tuż nad szeroką półką monolitu (`< 0,5 mm`) półka nadal dominuje ściskanie mimo mniejszego `d_eff`; obwiednia `visc_deff_env` (`prev_env > 1,35 * d_c`) wstrzymuje aktualizację lepkości na czas zejścia z progu.

---

## Przypadek #7 · `20270101_123303_CAL_1X_1.8s_40um_UV90_Conjure_Sculpt_B` (Weryfikacja v2.2 na żywo, `s4u16k_revB`)

- **Sprzęt / soft:** `s4u16k_revB` (`16K Rev B V1.5.7B`, czujnik `39 Hz`, grzałka ON), CFW `v1.5.7` + **Tilt Physics v2.2 Etap 1–2** + hamowanie `RAMPMODE=1` i grzanie wanny przy wolnym peelu (`0ddf8bc`), Full Auto `Balanced`, `40 µm`, `600` warstw (`Zmax = 24,0 mm`, `3,49 h`), **`Conjure Sculpt Beige`** (`300–650 mPa·s`, grzane do `34,9 °C`, zakres `34,5–35,5 °C`).

| Strefa (`40 µm`) | `cm² / max_isl` | `squish` | `ret_v2` | `wait` | `t_tail` | `r500` | **Live v2.2 `visc_idx`** |
|---|---:|---:|---:|---:|---:|---:|---:|
| **Z0 Low-Z** (`L51–125`) | `25,0 / 25,0` | `1387 g` | `30°/s` | `29,5 s` | `2655 ms` | `0,64` | **`1,61×`** `[Viscous]` *(limit Low-Z)* |
| **Z1 Mono** (`L126–225`) | `20,0 / 20,0` | `1046 g` | `24°/s` | `20,8 s` | `2307 ms` | `0,59` | **`1,93×`** `[Heavy]` (`1,87–1,96`) |
| **Z2 Mono** (`L226–325`) | `12,0 / 12,0` | `613 g` | `22°/s` | `11,3 s` | `1510 ms` | `0,45` | **`2,08×`** `[Heavy]` (`1,98–2,19`) |
| **Z3 4×2** (`L326–425`) | `8,0 / 2,0` | `156 g` | `76°/s` | `3,5 s` | `696 ms` | `0,00` | **`2,04×`** `[Heavy]` *(stabilne)* |
| **Z4 1×2** (`L426–525`) | `2,0 / 2,0` | `0 g` | `76°/s` | `2,1 s` | `—` | `0,00` | **`2,04×`** `[Heavy]` *(stabilne)* |
| **Z5 Tip** (`L526–600`) | `0,5 / 0,5` | `1 g` | `108°/s` | `1,7 s` | `—` | `—` | **`2,04×`** `[Heavy]` *(stabilne)* |

- **Kluczowe potwierdzenia z żywego druku:**
  - **Niezależność od geometrii na gęstej żywicy:** przy `20 → 12 cm²` `t_tail` spadło `1,53×` (`2307 → 1510 ms`), ale `t_tail / t_ref` zmieniło się tylko `2,75 → 2,90` (`+5%`), trzymając `visc_idx` w paśmie **`1,93–2,08× [Heavy]`** — a przez wszystkie `275` warstw małych wysp (Z3–Z5) pozostało sztywno na **`2,04×`** bez fałszywego spadku w `Thin`. *(Dodatkowo `40 µm` vs `50 µm` fizycznie wydłuża czas Stefana o $(50/40)^3 \approx 1,95\times$.)*
  - **Hamowanie `TMC5130 RAMPMODE=1` (`0ddf8bc`):** `stop_deg − brake_deg` na `569` skróconych warstwach: mediana **`0,30°`**, `p95 = 0,90°`, `max = 1,20°`.
  - **Grzanie wanny 16K podczas wolnego peelu (`0ddf8bc`):** grzałka pracowała w trakcie `lift` (`946` wierszy) i `drop` (`381` wierszy), utrzymując `34,9 °C` (`±0,5 °C`) przez `3,49 h`.
  - **Bezpieczeństwo i zgodność SIL:** `WAIT_MAX = 0` (`600/600` settled), `pull_guard = 0`, `chatter_flags = 0`, `suction = 0`; Tilt Sim Lab SIL replay `lim_eff_mae = 0,5 g`, `start_ds_mae = 1,54°/s`, `tilt_reason_match = 99,5%`, `auto_flags_match = 99,7%`.
  - **Dotrenowany model ML 12K w Tilt Sim Lab (`9` sesji, `12 999` warstw, `5` grup):** po dodaniu wież ECO (`409` w.) i Hyperfine (`474` w.) błąd MAE siły na nieznanej geometrii wyniósł `269–287 g` vs `2703–3229 g` baseline (`10–11×` lepiej).
