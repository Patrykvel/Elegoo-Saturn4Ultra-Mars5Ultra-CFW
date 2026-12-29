**Language:** Polski | [English](plan_tilt_physics_v2.md)

# Plan przebudowy fizyki ruchu Tilt — **Full Auto Physics v2**

**Status:** Etap 0 skalibrowany i zweryfikowany *(7 realnych wydruków 12K + 16K; gotowe pod Etap 1 w C)*  
**Targety:** 6/6 (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`)  
**Powiązane dokumenty:** [`plan_full_auto_tilt.md`](plan_full_auto_tilt.md) · [`tilt_automation_audit.md`](../tilt_automation_audit.md) · [`dynamic_tilt.txt`](../dynamic_tilt.txt) · [`dynamic_wait.txt`](../dynamic_wait.txt)  
**Powiązane moduły:** `mods/src/sgtap/sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgcurve.h`, `sgtilt.c`, `sgwait.c`, `tools/analysis/log_audit.py`

---

## 1. Przegląd źródeł zewnętrznych i naszych danych eksperymentalnych

### 1.1 Co mówi literatura naukowa i inżynieria branżowa

1. **Jan Mrázek (`blog.honzamrazek.cz` — *mind.dump()*):**
   * **Eksperymenty z tensometrem („mit wielkiej siły odrywania”):** czysta adhezja warstwy utwardzonej do folii FEP jest stosunkowo niewielka. Największe, destrukcyjne siły (`10–20 kg`) występujące w cyklu druku pochodzą przede wszystkim z oporu lepkiego przepływu ściskanego filmu żywicy zgodnie z **prawem Stefana dla przepływu ściskającego**:
     $$F = \frac{3\pi\,\eta\,R^4}{2\,h^3}\,\frac{dh}{dt}$$
     gdzie $\eta$ to lepkość dynamiczna żywicy, $R$ — promień przekroju wyspy, $h$ — grubość szczeliny, a $\frac{dh}{dt}$ — prędkość zbliżania. Dominują człony $R^4$ oraz $1/h^3$ — największy skok ciśnienia zachodzi dopiero w ostatnich ułamkach milimetra przed dnem.
   * **Ugięcie ramy i sprężyn stołu:** w Saturn 4 Ultra i Mars 5 Ultra stół wisi na **4 sprężynach samopoziomujących**. Zbyt szybki powrót kuwety ściska te sprężyny; jeśli UV odpali zanim żywica ucieknie i sprężyny się rozprężą, pojawiają się *blooming*, stopa słonia, zawyżona grubość warstw bazowych i rozwarstwienia.
   * ***Wait Before Print* (czas osiadania przed ekspozycją):** kluczowy parametr jakościowy — u nas rozwiązany dokładniej niż statyczne szacunki pola z UVTools dzięki 40 Hz `Dynamic Wait` i nowemu wskaźnikowi *Squish Viscosity Index* (`t_tail` od `+0.3 s`).
   * ***Wait After Cure* (*dark polymerization*):** polimeryzacja rodnikowa trwa jeszcze ok. `0.5–1.5 s` po zgaśnięciu UV. Krótka pauza przed startem ruchu wzmacnia świeżą („zieloną”) warstwę, co stanowi fizyczny fundament szybkich profili druku („Vroom”).

2. **Xiangquan Wu, Qin Lian, Dichen Li & Zhongmin Jin (2017)** — *„Tilting separation analysis of bottom-up mask projection stereolithography based on cohesive zone model”* (*Journal of Materials Processing Technology*, Vol. 243, s. 184–196) oraz **Yayue Pan & Haiyang He (2017)** — *„Study of separation force in constrained surface projection stereolithography”* (*Rapid Prototyping Journal*):
   * **Model strefy kohezyjnej (CZM) dla uchylnej kuwety:** w przeciwieństwie do podnoszenia pionowego w osi Z (jednoczesne oderwanie całej powierzchni $A$), kuweta uchylna realizuje **progresywną propagację linii pękania** (jak odklejanie taśmy od jednej krawędzi).
   * **Szerokość frontu vs pole:** szczytowa siła $F_{\max}$ zależy przede wszystkim od **chwilowej szerokości frontu odrywania $W_x$**, sztywności kohezyjnej układu i lepkości, natomiast całkowita praca $\int F\,d\theta$ rośnie z polem przekroju i odległością od zawiasu.
   * **Prędkość kątowa $\omega$:** wyższe $\omega$ zwiększa pozorną energię pękania (składowa lepkosprężysta i podciśnienie pod linią frontu), ale **nie usuwa bazowej energii pękania granicy żywica–FEP** ($F_{\text{static}}$).

3. **Formlabs** (patenty US `10,201,963`, `10,926,457`, `11,590,689` — *Systems and methods for an improved peel operation during additive fabrication*):
   * Mechanika zawiasu i dźwigni obniża pik siły poprzez zamianę równoczesnego odrywania na linię pękania.
   * **Fizyczny kompromis uchylnej kuwety:** pojawia się **niesymetryczne ścinanie boczne oraz moment gnący (*lateral shear / twist*)**, szczególnie niebezpieczne dla wysokich, smukłych obiektów wiszących na wąskich końcówkach podpór.

4. **Prusa Research — Original Prusa SL1 / SL1S SPEED** (`prusa3d/Prusa-Firmware-SL1`, FW 1.8.0+):
   * Jedyny inny otwarty firmware pod drukarkę z uchylną kuwetą. Zrezygnował z zamkniętych presetów (*Fast / Slow / High Viscosity*) na rzecz **3 prostych mechanizmów fizycznych**:
     1. `Area Fill Threshold` — wybór profilu prędkości i opóźnień według pola przekroju warstwy,
     2. `Delay Before Exposure` — główny parametr dla żywic o wysokiej lepkości,
     3. `Delay After Exposure` — pauza *dark curing* przed rozpoczęciem odrywania.
   * Podkreśla również, że **samo kołysanie kuwety aktywnie miesza żywicę i przyspiesza jej napływ (*reflow*)** znacznie skuteczniej niż ruch pionowy Z — dlatego nie trzeba nadmiernie pogłębiać skoku wyłącznie w celu dopływu żywicy.

5. **Co wyróżnia nasz projekt:** żadne z powyższych źródeł (ani Prusa, ani Formlabs, ani literatura akademicka) nie łączyło wcześniej **zamkniętej pętli tensometru 40 Hz z dekodowaniem natywnego obrazu RLE w locie** na uchylnej kuwecie.

---

### 1.2 Empiryczne dane z 7 realnych wydruków (`12K` rzadka + `16K` gęsta żywica)

| Wydruk | Mediana `cm²` | Mediana `peak_g` | Stress (`g/cm²`) | `peak°` | `sep°` | `stop°` | `V1` | `squish` | Czas/warstwę |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `mk16a1_body` *(12K, rzadka)* | `1.3` | `664 g` | `495` | `10.2°` | `19.4°` | `48.2°` | `70 °/s` | `0 g` | `4.0 s` |
| `auto_mode_test` *(12K, rzadka)* | `3.2` | `1398 g` | `409` | `11.6°` | `21.4°` | `53.2°` | `67 °/s` | `54 g` | `3.8 s` |
| `Island_test` *(12K, rzadka)* | `1.8` | `338 g` | `159` | `13.6°` | `42.9°` | `61.2°` | `70 °/s` | `0 g` | `4.1 s` |
| `Cones_v3` *(12K, rzadka)* | `1.9` | `1603 g` | `811` | `10.1°` | `18.5°` | `47.8°` | `70 °/s` | `0 g` | `4.0 s` |
| `suction_tower` *(12K, rzadka)* | `2.3` | `1438 g` | `543` | `9.8°` | `18.1°` | `47.7°` | `70 °/s` | `124 g` | `8.7 s` |
| `Siraya_v5` *(12K, rzadka)* | `0.5` | `1313 g` | `1828` | `11.7°` | `32.5°` | `48.0°` | `100 °/s` | `481 g` | `9.5 s` |
| `KorokDiorama-Base` *(16K, gęsta, 2,194 w.)* | `21.7` | `3733 g` | `190` | `12.2°` | `17.5°` | `71.2°` | **`10 °/s`** | `791 g` | `12.1 s` |

**Skalowanie siły z powierzchnią (3,764 warstwy z rzadkiej żywicy + `KorokDiorama`):**
* `0.3–1.0 cm²` (`n=869`): mediana `362 g` (`530 g/cm²`)
* `1.0–2.0 cm²` (`n=1,028`): mediana `609 g` (`464 g/cm²`)
* `2.0–4.0 cm²` (`n=736`): mediana `1,272 g` (`428 g/cm²`)
* `4.0–7.0 cm²` (`n=650`): mediana `1,744 g` (`342 g/cm²`)
* `7.0–11.0 cm²` (`n=481`): mediana `2,899 g` (`316 g/cm²`)
* `21.7 cm²` *(gęsta, `KorokDiorama`)*: mediana `3,733 g` (`190 g/cm²`)

**Czułość siły piku na prędkość odrywania (`auto_mode_test`, `cm² ∈ [2..5]`, `n=401`):**
* `≤ 35 °/s` (`n=80`): mediana **`414 g/cm²`**
* `36–65 °/s` (`n=60`): mediana **`389 g/cm²`**
* `> 65 °/s` (`n=261`): mediana **`483 g/cm²`**

Wniosek: **3-krotne spowolnienie zmniejsza pik siły tylko o ok. `15–20%`**, ponieważ **`~75–85%` oporu to statyczna adhezja $F_{\text{static}}$** (zależna od chemii żywicy, ekspozycji, napięcia FEP i szerokości frontu), a nie od prędkości silnika.

**Korelacje w korpusie `KorokDiorama` (`n=1,785`, bez przyssawek):**
* `peel_cm2`: $r(\text{peak\_g}) = -0.189$, $r(\text{work}) = +0.426$
* `peel_peak_band_cm2`: $r(\text{peak\_g}) = +0.131$, $r(\text{work}) = +0.241$
* `peel_max_isl_cm2`: $r(\text{peak\_g}) = -0.004$, $r(\text{work}) = -0.047$
* `peel_ymax`: $r(\text{peak\_g}) = -0.219$, **`r(work) = +0.686`**

**Odwrócenie ochrony w obecnym `Full Auto v1`:**
* `auto_mode_test` *(mały detal `3.3 cm²`)*: `lim_eff = 1,780 g` → efektywnie **`540 g/cm²`**, mediana `Release V1 = 67 °/s`, `0%` warstw uwięzionych na `≤ 12 °/s`.
* `KorokDiorama` *(masywna baza `21.8 cm²`)*: `lim_eff = 3,830 g` → efektywnie **`175 g/cm²`**, mediana `Release V1 = 10 °/s`, **`77.0%`** warstw uwięzionych na dnie prędkości.

---

## 2. Audyt fizyczny obecnego sterowania (6 zidentyfikowanych luk)

1. **Stały `Max peel force` w `Manual` oraz podwójne cięcie `peak_band × A^0.75` + brak „szyjki podparcia” (`sgauto.h:222-275`):**
   * Najpierw `peak_band_cm2` obcina pole do ~28 mm paska Y (`24.4 → 10.9 cm²`), następnie `4.0 * (mono / 4.0)^0.75` obcina je drugi raz (`→ ~8.5 cm²`), a twardy sufit `6,000 g` dodatkowo ścina duże bazy.
   * Brakuje rozróżnienia między `20 cm²` stojącym na solidnych ścianach/stole a `20 cm²` wiszącym na `2 cm²` cienkich podpór (*support neck*).

2. **Pętla `sgdl.c` traktująca prędkość jako liniowy regulator siły + pułapka martwej strefy `75–100%` (`sgdl.c:21, 307`):**
   * Gdy `limit < F_static`, regulator wpada w *windup*: schodzi do `10 °/s`, zyskując zaledwie kilkanaście procent siły kosztem godzin wydruku.
   * W `KorokDiorama` spośród `1,840` warstw przyklejonych do `≤ 14 °/s` aż **`1,090` warstw było poniżej `lim_eff`**, lecz martwa strefa `DL_BAND_LO = 0.75` zamroziła je na `10 °/s` (pozostałe `750` warstw miało $F_{\text{static}} > \text{lim\_eff}$).

3. **Brak kompensacji drogi hamowania TMC5130 (`VMAX = 0` w `sgtilt.c:1698`):**
   * Przy rampie zwalniania TMC5130 ($D_{\max} \approx 55\,^\circ/\text{s}^2$) hamowanie z `vfast = 50 °/s` do `0` trwa dokładnie $\theta_{\text{brake}} = v^2 / (2 D_{\max}) \approx \mathbf{22.1^\circ}$.
   * Zmierzone w `KorokDiorama` (`MIN_ANGLE`, `n=33,795` próbek): mediana **`+22.1°`**, p90 **`+22.6°`**, max **`+23.1°`**. Przy `L 2050` (`0.95 cm²`, oderwanie przy `5.0°`) bramka `44°` wyhamowała dopiero na `66.5°`.

4. **Ignorowanie kinematyki korby mimośrodowej $h(\theta) = R(1-\cos\theta)$, $v_z(\theta) = R\omega\sin\theta$:**
   * **Release:** mediana piku na wszystkich wydrukach to `10–13°` (`KorokDiorama`: `11.8°`, $\sin 11.8^\circ = 0.204$, skok pionowy dopiero `1.2%`), mediana `sep_deg = 17.0°` ($\sin 17^\circ = 0.292$). Korba sama zwalnia pionowy start **4–5×** — `10 °/s` na silniku to ledwie ~`2 °/s` ruchu pionowego.
   * **Return (`sgauto.h:725`):** miękkie lądowanie startuje już od `ret_ang = 50°` (otwarta szczelina, znikomy opór filmu), podczas gdy wybuch ciśnienia Stefana ($1/h^3$) zachodzi dopiero poniżej `25–30°`. W `KorokDiorama` `L 16–35` przy `rv2 = 84 °/s` wbiło `8.3–9.8 kg` ścisku w sprężyny i wywołało medianę **`57.9 s`** czekania w `Wait`.

5. **Przedwczesne `vfast` dla długich obiektów jednoczęściowych (`zones == 1`, `ymax ≥ 0.75`, `sgpeel.c:716-729`):**
   * Dla każdego `zones == 1` kod ustawia `vfast_gate = 0.0`.
   * Na `L 100–1400` w `KorokDiorama` pojedynczy element ciągnie się pod sam zawias (`ymax = 0.93–0.97`): przód odpuszcza przy `12–19°`, odpala `vfast`, a tylna ściana nadal ciągnie `650–2,000 g` jeszcze przy `28–42°`.

6. **Nadmiernie konserwatywny `min_deg` + `sp_geom_angle` (`sgpeel.c:615-665`, `sgauto.h:737-743`) zsumowany z overshootem:**
   * Na `L 1600–2050` krzywa `F(θ)` spada do `0–30 g` już przy `15–20°`, ale `gate = 44–50°` plus overshoot `+22°` zatrzymują kadź dopiero na `66–73°` (mediana **`53.8°`** martwego ruchu po oderwaniu, mimo że kołysanie kuwety zapewnia sprawny *reflow*).

---

## 3. Współistnienie trybów: `Manual` (100% zachowany) vs `Full Auto Physics v2`

Zmiany zachowują dotychczasową architekturę nieinwazyjnej nakładki (*overlay*):

* **Tryb `Manual` (`ta_cfg.on == 0`):**
  * 100% dotychczasowych ręcznych nastaw pozostaje nietknięte: `Tilt Speed Profile`, ręczny `Dynamic Lift` ze stałym limitem w gramach, ręczny `Dynamic Tilt` (`Min angle`, `Follow-through`, `Rebound %`, `Geometry Gate`, `Snap-off`) oraz ręczny `Dynamic Wait`.
  * Przełączanie `Full Auto ↔ Manual` nigdy nie nadpisuje plików `TILTCUSTOM`, `DYNLIFT`, `SMARTPEEL` ani profili `#sgprof 2`.
* **Tryb `Full Auto Physics v2` (`ta_cfg.on == 1`):**
  * Z zewnątrz zachowuje prosty wybór **Delicate / Balanced / Tough** (oraz opcjonalny własny `stress_g`).
  * Pod spodem zastępuje dotychczasowe sprzężenie zwrotne nowym modelem fizycznym (Filary 1–5 poniżej).
* **Otwarta decyzja dla kompensacji hamowania TMC5130 ($\theta_{\text{lead}}$):**
  * Domyślnie aktywna w **obu trybach** (jako poprawka fizycznej dokładności stopu — `45°` oznacza realne `~45°`, a nie `67°`). Jeśli potrzebne będzie 100% identyczne zachowanie historyczne w `Manual`, można ograniczyć ją flagą wyłącznie do `Full Auto`.

---

## 4. Architektura i równania **Full Auto Physics v2** (5 filarów)

### Filar 1 — `Release V1` sterowane ryzykiem geometrii + *Support-Neck Factor* + anty-windup na $F_{\text{static}}$ (`sgauto.h`, `sgdl.c`)
* **Śledzenie szyjki podparcia (`support_neck_cm2`):** po wyjściu z raftu (`raft_done == 1`) wyznaczamy bieżące minimum przekroju nośnego z 3-warstwowej mediany (dla `cm² >= 0.25 cm²`, podłoga bezpieczeństwa `0.4 cm²`), aby pojedynczy szum RLE nie zaniżył referencji. Współczynnik przewieszenia i współczynnik redukcji:
  $$\text{neck\_ratio} = \begin{cases} \dfrac{\text{cm}^2}{\max(\text{support\_neck\_cm}^2,\; 0.4)} & \text{gdy } \text{cm}^2 > \text{support\_neck\_cm}^2 \\ 1.0 & \text{w przeciwnym razie} \end{cases}$$
  $$f_{\text{neck}} = \text{clamp}\big(1.0 - 0.08 \cdot \max(0,\; \text{neck\_ratio} - 2.0),\; 0.55,\; 1.0\big)$$
  * **Przykłady liczbowe:**
    * *Solidna baza* (`KorokDiorama`, `10.6 → 22 cm²`): $\text{neck\_ratio} \approx 2.1 \Rightarrow f_{\text{neck}} \approx \mathbf{0.99}$ (brak sztucznego ograniczania).
    * *Lekko podparta figurka* (`1.5 → 12 cm²`): $\text{neck\_ratio} \approx 8.0 \Rightarrow f_{\text{neck}} = \mathbf{0.55}$ (silna ochrona przed urwaniem na szyjce podpór).
* **Nowe efektywne pole i liniowy limit siły:** usuwamy podwójne cięcie `peak_band × A^0.75` — małe detale (`≤ 6 cm²`) mieszczą się w jednym froncie odrywania, powyżej `6 cm²` rośniemy łagodniej (`0.75`):
  $$\text{eff} = \max\big(\text{peak\_band\_cm}^2,\; \min(\text{cm}^2,\; 6.0) + 0.75 \cdot \max(0,\; \text{cm}^2 - 6.0)\big)$$
  $$\text{lim\_eff} = \text{clamp}\big(\text{peak\_min} + \text{stress\_g} \cdot \text{eff} \cdot f_{\text{neck}},\; \text{lim\_min},\; \text{lim\_max}\big)$$
  * `stress_g` (skalibrowane w Etapie 0): **`260 / 400 / 540 g/cm²`** (*Delicate / Balanced / Tough*).
  * `lim_max`: `8,000 g` na 10" (`s4u12k_*`, `s4u16k_*`) i `5,000 g` na 7" (`m5u_*`).
  * `lim_min`: `max(400 g, peak_min + stress_g * 3.5)`.
* **Feed-forward `Release V1`:** zdrowa prędkość przelotowa (`50 / 70 / 100 °/s` dla *Delicate / Balanced / Tough*) skalowana lepkością (`visc > 1.35`) na ciągłym, dobrze podpartym korpusie; celowe limity ochronne: `≤ 20 °/s` przy potwierdzonej przyssawce (`suction == 2`), `≤ 24 °/s` przy świeżym nawisie (`new_area >= 1.5 cm²`) lub *chatter*, oraz redukcja przy `neck_ratio >= 3.5`.
* **Anty-windup znormalizowany do naprężenia + zawężenie deadbandu (wyłącznie w `Full Auto`, przez flagę do `dl_ctl_update()`):**
  * Wyjście z raftu startuje płynnie od `dl_f = 0.70` (natychmiastowa kotwica `ref_v1` / `ref_stress` na pierwszej czystej warstwie po rafcie).
  * Przy `dl_f < 0.70` próba łagodnego powrotu już przy `peak_g < 0.95 * lim_eff` (powyżej `dl_f >= 0.70`: `0.82 * lim_eff`).
  * Jeśli spowolnienie o `≥ 25%` względem `ref_v1` obniżyło jednostkowe naprężenie `(peak - peak_min) / eff` o `< 12%` (czysta adhezja statyczna $F_{\text{static}}$) bez przyssawki, *chatter* i nowego nawisu — utrzymanie podłogi **`max(22 °/s, 0.40 * base_r1)`** zamiast blokady na `10 °/s`.

### Filar 2 — Kompensacja drogi hamowania TMC5130 ($\theta_{\text{lead}}$) (`sgtilt.c`, `sgpeel.c`)
* Wyprzedzenie wysłania `VMAX = 0` o wyliczoną drogę hamowania:
  $$\theta_{\text{lead}} = \text{clamp}\!\left(\frac{v_{\text{act}}^2}{2\,D_{\text{eff}}},\; 0,\; 26^\circ\right)$$
  gdzie $v_{\text{act}}$ pochodzi z `R_VACTUAL` (lub aktywnego `VMAX`), a $D_{\text{eff}}$ startuje od `55 °/s²` i kalibruje się przez EMA z realnie zmierzonej drogi `stop_deg - trig_deg` na każdej skróconej warstwie (działa jednolicie na 12K/16K/M5U).
* **Warunek bezpieczeństwa:** hamowanie nigdy nie startuje przed potwierdzeniem `sep_deg + min_clear` ani podczas aktywnego `sec_pull` / `reb_lost`.

### Filar 3 — Ochrona `vfast` dla długich obiektów jednoczęściowych (`sgpeel.c`)
* Dla `zones == 1` o dużej rozpiętości w osi Y (`ymax - ymin >= 0.40` i `ymax >= 0.75`) wymagamy głębszego odbicia (`rebound >= 60%`) lub przekroczenia `0.55 * geom_deg` przed włączeniem `vfast`, aby nie przyspieszać w połowie odrywania tylnej ściany przy zawiasie.

### Filar 4 — Return S2 dopasowany do kinematyki $h(\theta)$ i lepkości (`sgauto.h`, `sgtilt.c`)
* Zawężenie kąta przełączenia miękkiego lądowania `ret_ang` z `50°` do **`25–35°`**: szybki zjazd `t1 = 136–144 °/s` przez otwartą szczelinę, a w strefie $1/h^3$ miękkie `t2` sterowane bezpośrednio przez `squish_g`, `t_tail` (*Squish Viscosity Index*) i ochronę bliskości stołu (`Z < 5 mm`).

### Filar 5 *(opcjonalny, P2)* — Adaptacyjny *Rest After Cure* (*dark polymerization*) (`sgwait.c`, `sgauto.h`)
* Wykorzystanie istniejącego pola `P + 0x254` (`rest_time_before_lift`, zob. [`dynamic_wait.txt`](../dynamic_wait.txt)): opcjonalna krótka pauza `0.5–1.0 s` po zgaśnięciu UV **wyłącznie** na warstwach wysokiego ryzyka (raft, duży nawis `new_area_cm2`, przyssawka, cienka szyjka), gdy plik slicera ustawia `0 s`. Zwiększa wytrzymałość zielonej warstwy przed przyłożeniem bocznego momentu ścinającego.

---

## 5. Narzędzie analityczne 2D/3D i symulator (`tools/analysis/log_audit.py`)

Rozbudowa istniejącego [`tools/analysis/log_audit.py`](../../tools/analysis/log_audit.py) (domyślny tryb tekstowy ~30 linii pozostaje do szybkiego, oszczędnego tokenowo audytu):

* **`--html <raport.html>`:** generuje samowystarczalny plik HTML (zero zewnętrznych bibliotek) zawierający:
  * interaktywny, obracany wykres 3D **`F(θ, Layer)`** (Release) oraz **`F(t, Layer)`** (Wait relaxation / `t_tail`),
  * zsynchronizowane wykresy 2D: `Peak vs lim_eff vs Release V1` (podświetlenie pułapki `10 °/s`), `sep_deg vs gate_deg vs stop_deg` (pas overshootu hamowania) oraz geometrię/termikę (`cm²`, `support_neck`, `squish_g`, `wait_s`, `tank_c`).
* **`--sim [--preset 0|1|2]`:** symuluje `Full Auto v1` vs `Full Auto v2` na dowolnym logu (w tym na wszystkich 7 logach referencyjnych) i wypisuje zestawienie zmian: mediana `V1`, `stop_deg`, liczba warstw uwięzionych na `10 °/s`, `support_neck_cm2` oraz szacowana oszczędność czasu.

---

## 6. Oczekiwane mierzalne efekty (Before / After)

| Obszar | `Full Auto v1` (obecny) | `Full Auto Physics v2` (cel) |
|---|---|---|
| **Duży model, gęsta żywica** (`KorokDiorama`, 8 h) | `V1 = 10 °/s` (77% warstw), `stop° = 71°` (`+22°` overshoot), `L 16–35` `rv2 = 84 °/s` → `9.8 kg` squish / `58 s` Wait | `V1 ≈ 35–55 °/s` w korpusie, `stop° ≈ gate° ± 2°`, miękkie `25–35°` lądowanie na niskim Z → szacowane skrócenie o **`~1.0–1.8 h`** |
| **Rzadka żywica** (`auto_mode_test`, `mk16a1_body`, `Siraya_v5`) | Pełna prędkość, ale overshoot `stop°` i miękki Return już od `50°` | Zachowana pełna prędkość, precyzyjny stop bez `+22°` poślizgu, szybszy Return przez otwartą szczelinę (`50° → 30°`) |
| **Cienkie podpory / duże przewieszenia** | Brak pojęcia `support_neck_cm2`, przedwczesne `vfast` dla `zones == 1`, `ymax ≥ 0.75` | Jawna redukcja limitu i prędkości przez `neck_ratio`, bezpieczne `vfast` na długich częściach + opcjonalny *dark-cure rest* |
| **Tryb `Manual`** | Stały limit w `g`, ręczne profile | **100% zachowany bez zmian** *(plus dokładniejsze hamowanie, jeśli pozostawimy $\theta_{\text{lead}}$ współdzielone)* |

---

## 7. Plan etapowego wdrożenia i weryfikacji

1. **Etap 0 — Symulator i wizualizator 2D/3D (Python, zero zmian w C) — *Ukończony i skalibrowany*:**
   * Dodane `--html <raport.html>` i `--sim --preset {0,1,2}` w `tools/analysis/log_audit.py`.
   * Zweryfikowane na 7 realnych logach: `Balanced (400 g/cm²)` daje `0` naruszeń w `suction == 2`, `0` zablokowanych warstw bez przyssawki na 5 z 6 logów z rzadką żywicą (plus 1 warstwa przejściowa `L49` na `Z=1.75 mm` w `Siraya_v5`, `11.5 °/s`) oraz **`-65.8 min (-13.7%)`** na `KorokDiorama-Base` (`V1: 10 → 65.4 °/s`, `stop°: 71.4 → 51.5°`).
2. **Etap 1 — Rdzeń C (Filary 1–4) + testy hostowe:**
   * Zmiany w `sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgtilt.c`.
   * Testy jednostkowe (`sgautotest.c`, `sgdltest.c`, `sgpeeltest.c`) z ASan/UBSan, sprawdzenie `tools/analysis/check_addrs.py`, kompilacja iteracyjna `s4u12k_v154B`.
3. **Etap 2 — Testy sprzętowe na żywo:**
   * Wydruk porównawczy na `s4u12k_revB` (rzadka żywica) oraz `s4u16k_revB` (gęsta żywica).
   * Weryfikacja przez `log_audit.py --html`: kalibracja $D_{\text{eff}}$ hamowania i spadek błędu `stop_deg - gate_deg` z `+22°` do `±2°`.
4. **Etap 3 *(opcjonalny)* — Adaptacyjny *Rest After Cure* (`P + 0x254`):**
   * Włączenie opcjonalnej pauzy `0.5–1.0 s` na warstwach wysokiego ryzyka po walidacji Etapu 2.
