> **Archival (historical v1 plan):** implemented in `v1.5.x`. For the current algorithm state, doc map, and mandatory pre-change checklist see [`../tilt_physics_notes_PL.md`](../tilt_physics_notes_PL.md); for the next iteration see [`plan_tilt_physics_v2.1_PL.md`](plan_tilt_physics_v2.1_PL.md).

# Plan implementacji trybu **Full Auto Tilt Control**

**Status:** Zaimplementowane na gałęzi `feat/full-auto-tilt` *(oczekuje na kalibrację progów `g/cm²` i weryfikację na żywych wydrukach `s4u12k_revB`)*  
**Punkt wyjścia:** CFW `V1.5.3+` (wszystkie 6 targetów: Saturn 4 Ultra 16K Rev A/B, Saturn 4 Ultra 12K Rev A/B, Mars 5 Ultra Rev A/B)  
**Powiązane moduły:** `sgauto.h`, `sgautotest.c`, `sglayer.c`, `sgpeel.c`, `sgdl.c`, `sgtilt.c`, `sgwait.c`, `sgweb.c`, `sgwebd.tcl`, `mods/src/www/` (`04_force.html`, `02_cards.css`, `03_api.js`, `04_heat_wait.js`, `05_settings.js`, `06_sys_tilt.js`, `07_expo_flex.js`, `08_layout_cal.js`, `11_cards_ux.js`)

---

## 1. Cel i założenia architektoniczne

Dodać opcjonalny tryb **Full Auto** dla całego bloku **Tilt & Motion**, który redukuje ~20 ręcznych suwaków (12 pól `Tilt Speed`, wspólne `N`, `dl_limit`, `min_deg`, `win_deg`, `grad_g`, `vis_mode`, `auto_slow`) do **jednego wyboru charakterystyki żywicy / podpór** (`Delicate / Balanced / Tough` lub docelowego naprężenia w `g/cm²`), **przy jednoczesnym pełnym zachowaniu obecnego trybu `Manual`**.

### Zasady nienaruszalne
1. **Brak destrukcji ustawień ręcznych:** `Full Auto` działa jako **warstwa polityki (overlay)** — nigdy nie nadpisuje zapisanych plików `TILTCUSTOM`, `DYNLIFT`, `SMARTPEEL` ani snapshotów `SETTINGS`. Przełączenie `Full Auto → Manual` natychmiast przywraca dokładne nastawy użytkownika.
2. **Integracja z Suction Cup Detector:** wykorzystujemy już wdrożony Hybrid Suction Cup Detector (`sglayer_cc.h`, `sp_suc_update`, `peel_log.csv`) i współdzielimy metryki RLE + korelację naprężenia z tensometrem.
3. **Przejrzystość (zero „czarnej skrzynki”):** w trybie `Full Auto` WebGUI i `peel_log.csv` zawsze pokazują dokładnie, jakie wartości efektywne (`lim_eff`, `start_ds`, `win_eff`, `gate_deg`, status `Auto-N` / `FEP boost`) automat wyliczył dla danej warstwy.
4. **Czysty C, testowalny na hoście:** cała matematyka polityki `Full Auto` żyje w czystym, bezalokacyjnym C (bez `libm`, bez wskaźników `chitu`, glibc 2.28-safe, `-Wall -Wextra -Werror`) z własnym zestawem testów jednostkowych na hoście + ASan/UBSan.
5. **Zgodność z 6/6 targetami:** wyłącznie makra `SG_*` z `sgaddr.h` (zero `#ifdef` na nazwy modeli).

---

## 2. Dynamiczny limit siły oparty o naprężenie (`g/cm²` × aktywny front odrywania)

### Problem obecnego statycznego `dl_limit` (w gramach)
Sztywny próg np. `2000 g` zachowuje się skrajnie źle na dwóch krańcach geometrii:
* **Mały detal na lekkich podporach (`~2 cm²`):** pik `450 g` jest daleko poniżej deadbandu `0.75 × 2000 g`, więc `sgdl.c` rozpędza `start_ds` aż do `100%`, mimo że naprężenie `225 g/cm²` potrafi zerwać podpory.
* **Pełny stół wielu elementów (`~80 cm²`):** pik `2400 g` daje łagodne `30 g/cm²`, ale przekracza sztywny limit `2000 g` i niepotrzebnie dławi prędkość do `10 °/s`.

### Rozwiązanie fizyczne dopasowane do przechylanej kadzi (tilt-vat)

W drukarce tilt-vat fala odrywania idzie od przodu (`y = 0`) do zawiasu (`y = 1`). Elementy stojące **obok siebie wzdłuż osi X** (ten sam pas Y) odklejają się jednocześnie i sumują siłę, natomiast elementy stojące **w kolejnych rzędach przód–tył** odklejają się sekwencyjnie.

1. **Nowa metryka w `sglayer.c` — `peak_band_cm2` (aktywny pas frontu Y):**
   * `sglayer.c` **już zbiera** liczbę zapalonych pikseli w `LP_NBAND = 16` pasach przód–tył (`lp_band_lit[16]`, każdy pas to ~`7.7 mm` na S4U / ~`5.3 mm` na M5U).
   * Obliczyć maksymalną sumę w ruchomym oknie `W` sąsiednich pasów (np. ~`25–30 mm` głębokości frontu = 3–4 pasy na S4U, 4–5 pasów na M5U) przeliczoną na `cm²` → **`peak_band_cm2`**.
   * Koszt: zero dodatkowego RAM-u (pętla po 16 elementach w `lp_finish_burst()`).

2. **Efektywne pole odrywane naraz (`eff_peel_cm2`):**
   * Nie mnożymy `cm2 × island_count` (`cm2` już jest sumą pól wszystkich wysp, a na podporach `island_count` potrafi sięgać 200 drobnych kropek).
   * Łączymy aktywny pas frontu (`peak_band_cm2`) z korektą na efekt ssawki pojedynczej dużej wyspy (`max_island_cm2`), ignorując las mikro-podpór (`max_island_cm2 < 0.2 cm²` nie podbija limitu).
   * Dokładna funkcja mieszania (np. wykładnik `α ∈ [0.70, 0.90]` dla dużego monolitu vs suma rozdzielonych wysp w pasie) zostanie dobrana w **Etapie 0** na realnych danych z `peel_log.csv`.

3. **Wzór na limit per warstwa z offsetem wyporności:**
   ```text
   lim_eff = clamp(peak_min + stress_g_cm2 * eff_peel_cm2, lim_min, lim_max)
   ```
   * **`peak_min`** — już wyliczona w `sgpeel.c` podłoga wyporności (kalibrowana masa stołu `0.27 × plate_g` + bieżąca kompensacja zanurzenia `sp_peakmin_with_buoy()`), dzięki czemu małe detale i podpory nigdy nie dostaną limitu poniżej tła hydrodynamicznego.
   * **`stress_g_cm2`** — jedyny główny parametr skali (presety `Delicate` / `Balanced` / `Tough` + opcjonalnie własna wartość `g/cm²`), niezależny od rozmiaru ekranu (działa jednakowo na Mars 5 Ultra 7" i Saturn 4 Ultra 10").
   * **`lim_min` / `lim_max`** — bezpieczne klamry mechaniczne (np. `lim_min = max(peak_min + 120 g, 350 g)`, `lim_max = 5500–6000 g`), chroniące folię i napęd.

---

## 3. Automatyzacja podparametrów Tilt Control (w trybie `Full Auto`)

| Obecny parametr ręczny | Zachowanie w trybie `Full Auto` | Źródło sygnału w `libsgtap.so` |
|---|---|---|
| **`dl_limit`** (`100–20000 g`) | Dynamiczne `lim_eff` na każdą warstwę (`peak_min + stress × eff_peel_cm2`) | `lp_band_lit[16]`, `max_island_cm2`, `plate_g`, `cur_air_ref` |
| **`base_layers` / `N`** (`0–999`) | **Auto-N (detekcja końca raftu):** `>= BottomLayerCount + transition` (CTB/GOO), utrzymywane do wykrycia przejścia raft → podpory (spadek `cm2` / `max_island_cm2` > 50% przy wzroście `island_count`), z bezpiecznym sufitem/podłogą w **mm** (np. `~1.0–1.5 mm` dla modeli bez raftu) | `w_bot` (`sgwait.c`), `sglayer.c`, `sgzmon.c` |
| **`grad_g` (rebound %)** (`10–80%`) | **SNR-adaptacyjny próg:** `max(32%, k × noise_g / peak_g)` z dotychczasowym `nrise`, `buoy_hold` i `reb_lost` | `wstat.nfloor`, `layer_min_g`, `sg_gauge_hz()` |
| **`min_deg` + `vis_mode`** (`40–130°`, `0/1`) | Geometry Gate zawsze aktywny (`128°` przy braku obrazu RLE) + minimalny kąt prześwitu pod reflow wyliczany z `max_island_cm2` i dźwigni zawiasu (podłoga mechaniczna `42–45°`) | `sglayer.c` (`max_island_cm2`, `ymax`, `max_island_ymax`) |
| **`win_deg` (follow-through)** (`0–40°`) | **Kompensacja dźwigni zawiasu + adaptacja FEP:** docelowy luz w mm przeliczany przez `1 / sp_hinge_lever_y(max_island_ymax)` (mniejszy kąt z przodu, większy przy zawiasie); powtarzające się `reb_lost` / `sec_pull` automatycznie dodają `+4..6°` na bieżący wydruk (rozciągnięty FEP) | `max_island_ymax`, licznik `reb_lost` / `sec_pull` w bieżącym wydruku |
| **Tilt Speed Profile** (12 pól S1/S2/Return) | Wysoki sufit Release S1 (`~80–90 °/s`) regulowany przez `sgdl.c`; Release S2 ograniczane przy wysokim oporze hydrodynamicznym po oderwaniu; **2-stopniowy Return** (`szybko → ~30° → miękkie lądowanie`), gdzie prędkość lądowania zwalnia automatycznie przy dużym piku squish na początku `wait` | `sgdl.c`, faza post-peel w `sgpeel.c`, pik squish z `sgwait.c` |
| **`auto_slow`** (`0/1`) | Zawsze włączone w tle (ma już zamkniętopętlowy `early-exit` przy `< 55% lim_eff`); docelowe spowolnienie skalowane rozmiarem skoku `max_island_cm2` | `sglayer.c`, `sgdl.c` |
| **Koordynacja z Suction Cup Detector** | Gdy wdrożony detektor (`suction == 2` w `sgpeel.c`) potwierdzi nieodpowietrzoną komorę ssącą → automatyczne obniżenie `start_ds` (`≤ 20 °/s`) + dodatkowy margines `win_deg` / blokada przedwczesnego skrócenia skoku | `sglayer_cc.h` (cavities) + anomalia peel stress / squish |
| **Synergia z Dynamic Wait** *(opcjonalnie)* | Jedna wspólna granica `Auto-N` zamiast osobnych liczników `tN` (`30`) i `dwen` (`20`), oraz automatyczna podłoga szumu `grad_eff = max(target, 2.2 × nfloor)` | `wstat.nfloor`, `Auto-N` |

---

## 4. Co zostaje pod kontrolą użytkownika (także w `Full Auto`)

1. **Przełącznik trybu:** `Full Auto` ↔ `Manual` (w górnym pasku `#tiltcard`).
2. **Wybór wytrzymałości żywicy / podpór:** 3 presety (`Delicate` / `Balanced` / `Tough`) + opcjonalna dokładna wartość naprężenia `g/cm²` (oraz ewentualne powiązanie domyślnego presetu z aktywnym *Resin Profile*).
3. **Włączniki główne i opcje ze skutkami ubocznymi (opt-in):**
   * `Dynamic Lift` / `Dynamic Tilt` (możliwość natychmiastowego powrotu do stocka przy diagnostyce),
   * `Snap-off finish` (`snap`, opt-in dla lepkich żywic),
   * `Quiet Tilt Motor` (`xmqsw`, preferencja akustyczna),
   * per-file `Slow layers` (`layertilt/*.txt`) jako ręczny bezpiecznik mający zawsze najwyższy priorytet.

---

## 5. Przejrzystość w WebGUI i telemetrii

* **Karta `Tilt & Motion` (`04_force.html`, `06_sys_tilt.js`, `07_expo_flex.js`):**
  * Segmented control `Full Auto | Manual` u góry karty (zgodny z `GUI_STYLE.md`, pełne tooltipy w `FEATURE_TIPS`).
  * W `Full Auto`: kompaktowy panel z wyborem `Delicate / Balanced / Tough` (+ opcjonalny stepper `g/cm²`), aktywnymi przełącznikami opt-in i pigułkami stanu na żywo (`Auto-N: Raft / Active`, `Lim: 1420 g (90 g/cm²)`, `Follow: 14° (hinge)`, ewentualnie `FEP +5°`).
  * Wykres `Dynamic Lift` (`Live layers`) rysuje **zmienną linię/schodek `lim_eff` dla każdej z ostatnich 14 warstw** zamiast pojedynczej płaskiej przerywanej linii.
* **Telemetria i logi (`peel_log.csv`, `live.json`, `13_telemetry.js`):**
  * Dodanie kolumn na końcu `peel_log.csv` (wstecznie kompatybilnie): `peak_band_cm2`, `lim_eff`, `auto_flags` (bitmaska: `auto_on`, `auto_n_raft`, `fep_boost`, `suction_guard`).
  * Eksport w `live.json` pod `tilt` / `dl` / `peel`, aby zarówno `Live Force`, jak i `Telemetry Studio` mogły porównywać rzeczywisty `peak_g` z adaptacyjnym `lim_eff`.

---

## 6. Kolejność realizacji i kryteria weryfikacji

### Etap 0 — Dane empiryczne
* Dodać eksport `peak_band_cm2` z istniejącego `lp_band_lit[16]` w `sglayer.c` i dopisać go jako kolumnę w `peel_log.csv`.
* Zebrać 3 referencyjne wydruki testowe na `s4u12k_revB`:
  1. Pojedyncza mała figurka na delikatnych podporach (`~1–3 cm²`),
  2. Pełny stół wielu elementów ułożonych w rzędach (`~50–90 cm²`),
  3. Duży pełny monolit (`max_island_cm2 > 20 cm²`).
* Na podstawie tych logów zweryfikować korelację `peak_g` vs `peak_band_cm2` i `max_island_cm2` oraz ustalić kalibrowane wartości `g/cm²` dla presetów `Delicate / Balanced / Tough`.

### Etap 1 — Czysta logika C i testy hostowe
* Dodać bezalokacyjny moduł polityki (np. `mods/src/sgtap/sgauto.h`) z czystymi funkcjami:
  * `sgauto_limit_g(...)` (naprężenie `g/cm²` + offset `peak_min` + klamry),
  * `sgauto_is_raft_layer(...)` (detektor `Auto-N` z `w_bot`, RLE i Z mm),
  * `sgauto_peel_params(...)` (`grad_g` z SNR, kompensowane `win_deg` + FEP boost, `gate_deg` reflow),
  * `sgauto_return_profile(...)` (2-stopniowe miękkie lądowanie z piku squish).
* Napisać testy jednostkowe na hoście (`sgautotest.c`, `-Wall -Wextra -Werror -fsanitize=address,undefined`) pokrywające: mały detal, pełny stół w 1 rzędzie vs 3 rzędach, las 200 podpór, model z raftem vs bez raftu (0.025 mm i 0.05 mm), rozciągnięty FEP (`reb_lost`), brak obrazu RLE (blind fallback) i 100% powrót do wartości `Manual` po wyłączeniu.

### Etap 2 — Integracja w `libsgtap.so` i `sgwebd.tcl`
* Podpiąć warstwę polityki w `sgtilt.c` (persystencja np. `<csvdir>/TILTAUTO`, wpis w snapshotach `#sgprof 2`, komenda `tiltauto ...`), `sgwait.c` (wspólny `Auto-N` / `nfloor`) i walidacja API w `sgwebd.tcl`.
* Sprawdzić kompilację ARM (`WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh`, zero ostrzeżeń, brak `__isoc23_*`) i testy regresyjne `sgpeeltest` / `sgdltest` / `sglayertest`.

### Etap 3 — WebGUI i walidacja na drukarce
* Dodać UI `Full Auto | Manual` w `mods/src/www/`, przebudować `tools/build_www.py --check`, przejść `audit_gui.py --strict`.
* Zweryfikować na żywym wydruku (`s4u12k_revB`) w `peel_log.csv` i Telemetry Studio: brak fałszywego dławienia na pełnym stole, poprawną ochronę małych detali oraz płynne przełączanie `Full Auto ↔ Manual`.
