# Jak działają razem algorytmy Tilt Control (przewodnik)

Ten dokument opisuje, jak współpracują wszystkie elementy sterowania tiltem w CFW:
- **Tilt Speeds** ([sgtilt.c](../mods/src/sgtap/sgtilt.c)) — własne prędkości, poprawka ruchu dwustopniowego, Slow Layers, Quiet Tilt PWM.
- **Layer Vision / Geometria** ([sglayer.c](../mods/src/sgtap/sglayer.c)) — podgląd strumienia SPI i wyliczanie geometrii warstwy (`cm2`, `ymin`, `ymax`, `zones`, `chord_mm`, `mono`).
- **Dynamic Lift** ([sgdl.c](../mods/src/sgtap/sgdl.c)) — adaptacyjna prędkość startowa `start_ds` + Auto-Slow + przyspieszenie `vfast`.
- **Dynamic Tilt & Unified Peel Detector** ([sgpeel.c](../mods/src/sgtap/sgpeel.c)) — detekcja oderwania (`peak_sep` / `nopeel`), ochrona zawiasu (Geometry Gate), wtórne odrywanie (`sec_pull`), `Snap-off burst` i skracanie kąta (`VMAX = 0`).
- **Tensometr i referencje** ([sglog.c](../mods/src/sgtap/sglog.c), [sgweb.c](../mods/src/sgtap/sgweb.c)) — próbki 40 Hz (12K/M5U) lub 5 Hz (16K), `PLATE` i `cur_air_ref()`.

---

## 1. Wielki obrazek — kto komu podaje dane

```mermaid
flowchart TD
    SPI["SPI LCD (sglayer.c)<br/>cm2, ymax, zones, chord_mm, mono"] -->|zatrzask w ekspozycji| GEOM["sp_cur_geom<br/>(dokładna warstwa N)"]
    SG["Tensometr (sglog.c)<br/>40 Hz CS1237 / 5 Hz UART"] -->|6 unikalnych próbek| BASE["base_raw<br/>(siła przed startem)"]
    JREF["Kalibracja w powietrzu<br/>jref.raw + PLATE (sgweb.c)"] -->|cur_air_ref| PMIN["peak_min<br/>0.27*PLATE + buoy_g"]

    GEOM --> DL["Dynamic Lift (sgdl.c)<br/>dl_ctl_geom -> start_ds"]
    GEOM --> GATE["Geometry Gate (sgpeel.c)<br/>geom_deg, gate_deg, vfast_gate, nopeel_deg"]
    BASE --> PMIN
    BASE --> DET["Unified Peel Detector (sgpeel.c)<br/>sp_det_feed / sp_det_angle (250 Hz)"]
    PMIN --> DET
    SG -->|próbki w locie| DET
    GATE --> DET

    DL -->|prędkość startowa| MOT["Silnik TMC5130 / fq6630 (sgtilt.c)"]
    DET -->|bit 1: vfast| MOT
    DET -->|opcja: Snap-off 12°| MOT
    DET -->|bit 0: VMAX=0 hamowanie| MOT
    DET -->|pre_vfast_min_g| DLU["dl_ctl_update()<br/>korekta start_ds na warstwę N+1"]
    DLU --> DL
```

**Najważniejsza zasada:** Dynamic Lift i Dynamic Tilt **nie mają dwóch osobnych detektorów**. Oba korzystają z **jednego** detektora w `sgpeel.c`, który podczas ruchu odrywania (`0..140°`) działa w pętli 250 Hz (co 4 ms) i wystawia dwa sygnały:
- **bit 1 (`vfast`)** — „warstwa puściła (albo nie ma peelu) i minęliśmy `vfast_gate`, można przyspieszyć silnik”.
- **bit 0 (`stop`)** — „minęliśmy `max(gate_deg, sep_deg + follow_deg)` i nie trwa wtórne odrywanie, można zahamować silnik (`VMAX = 0`)”.

---

## 2. Przebieg jednej warstwy krok po kroku

```mermaid
sequenceDiagram
    participant C as chitu (stock)
    participant L as sglayer.c
    participant T as sgtilt.c / sgdl.c
    participant P as sgpeel.c (250 Hz)
    participant M as Silnik TMC5130

    Note over C,L: 1. Ekspozycja UV warstwy N
    C->>L: Wysyła obraz warstwy po SPI
    L->>T: sp_latch_geom() zatrzaskuje cm2, ymax, zones, chord, mono

    Note over C,M: 2. Start ruchu odrywania (t_move)
    C->>T: Polecenie ruchu release (0 -> 140°)
    T->>T: dl_decide(): czyta base_raw + sp_cur_geom
    T->>T: dl_ctl_geom(): sprawdza soft-handoff / Auto-Slow / skok pola
    T->>M: Startuje ruch z prędkością start_ds
    T->>P: sp_arm(): liczy peak_min (+buoy_g) i bramki kątowe

    Note over P,M: 3. Ruch 0..140° (pętla sp_poll co 4 ms)
    loop co 4 ms
        P->>P: sp_det_feed(raw, deg) + sp_det_angle(deg)
        alt separacja potwierdzona (bit 1)
            P->>M: Przyspieszenie vfast (lub cap 50°/s blisko hamowania)
            P->>P: vfast_boosted = 1 (zamraża pik dla Dynamic Lift)
        end
        alt Snap-off włączony i !sec_pull (12° przed stop_target)
            P->>M: Krótki zryw na pełne vfast (zamraża reb_end)
        end
        alt stop_target osiągnięty i !sec_pull (bit 0)
            P->>M: VMAX = 0 (płynna rampa hamowania ~2.5-3°)
            P->>C: Synchronizacja axis->cur_steps + sp_short_pend = 1
        end
    end

    Note over T,P: 4. Koniec ruchu (dl_finish + sp_finish)
    P->>T: Przekazuje pre_vfast_min_g (pik sprzed vfast)
    T->>T: dl_ctl_update(): liczy start_ds na warstwę N+1
    T->>T: Zapisuje wiersz do peel_log.csv
```

---

## 3. Jak działają poszczególne moduły i jak się na siebie nakładają

### A. Priorytety i wyłączniki (kto ma pierwszeństwo)

| Warstwa / tryb | Tilt Speeds | Dynamic Lift (`start_ds` / `vfast`) | Dynamic Tilt (skracanie kąta) |
|---|---|---|---|
| **Slow Layers** (warstwa na liście) | Używa zestawu `SLOWTILT` | **Wyłączone** (`sl.active = 1`) | **Wyłączone** (`full 140°`) |
| **Warstwy bazowe (`layer <= N`)** | Blok 1 (`L <= N`) | **Aktywne** (startuje od `10 °/s`, `vfast` działa) | **Wyłączone** (`full_stroke = 1`, zawsze `140°`) |
| **Warstwy normalne (`layer > N`)** | Blok 2 (`L > N`) | **Aktywne** (+ Auto-Slow i 1-warstwowy soft-handoff na `N+1`) | **Aktywne** (skraca kąt po separacji) |

> **Ważne:** `Layer switch N` jest zsynchronizowany dwukierunkowo między Tilt Speeds (`TILTCUSTOM`) a Dynamic Tilt (`SMARTPEEL.base_layers`). Zmiana `N` w jednym miejscu automatycznie zmienia je w drugim.

---

### B. Próg siły `peak_min` i kompensacja wyporności

Gdy płyta robocza jest zanurzona w żywicy (niskie Z), wyporność wypycha ją w górę o ok. `+150..+200 g`. Gdy wanna zaczyna się odchylać, płyta traci tę wyporność i tensometr widzi spadek o `-150..-200 g` **nawet przy zerowej sile przyklejenia do FEP**.

Dlatego `sgpeel.c` wylicza dynamiczny próg `peak_min` dla każdej warstwy:
1. **Baza z wagi płyty:** `base_pmin = clamp(0.27 * PLATE_g, 80, 800)` (np. dla `1190 g` → `321.3 g`; bez kalibracji fallback z `SG_PEEL_PEAKMIN`: `350 g` 12K / `180 g` M5U / `100 g` 16K).
2. **Dodatek wyporności:**
   ```
   buoy_g = (base_raw - cur_air_ref) / k
   peak_min = base_pmin + clamp(buoy_g, 0, 0.75 * base_pmin)
   ```
   - `cur_air_ref()` zawsze bierze referencję z powietrza (`jref.raw` z kalibracji startowej), **nigdy** `wait tare` z Dynamic Wait (bo `wait tare` jest brane pod wodą/żywicą i wyzerowałoby `buoy_g`).
   - Gdy płyta wynurzy się ponad poziom żywicy, `buoy_g <= 0` i `peak_min` płynnie wraca dokładnie do `base_pmin`.

---

### C. Geometry Gate (`vis_mode`, ochrona zawiasu)

Wanna odchyla się na tylnym zawiasie (`ymax = 0` to przód, `ymax = 1` to zawias z tyłu). Ten sam skok kątowy daje z tyłu ponad **3× mniejsze** oderwanie pionowe niż z przodu (`lever = 1.0 - 0.68 * ymax`).

Na podstawie obrazu warstwy `sp_geom_angle()` wylicza minimalny kąt geometryczny `geom_deg` (z uwzględnieniem `mono` — cienkie podpory dostają wagę `0.25`, pełny monolit `1.0`). Następnie w zależności od liczby stref w osi przód–tył (`zones`):

| Przypadek | `vfast_gate` (kiedy wolno przyspieszyć) | `nopeel_deg` (kiedy uznać brak peelu) | `gate_deg` (minimalny kąt hamowania) | Dlaczego tak? |
|---|---|---|---|---|
| **Geometry Gate OFF (`vis=0`)** | `0°` | `20°` | `min_deg` (domyślnie `45°`) | Czysty detektor siły, zero ingerencji geometrii. |
| **1 strefa (`zones == 1`)** | `0°` | `clamp(20°/lever, 20°, geom_deg)` | `min_deg` (lub `geom_deg` przy `auto_slow`) | Realny peel nie jest sztucznie spowalniany, ale cienkie podpory pod zawiasem nie utną się na `20°`. |
| **Wiele stref (`zones >= 2`) — solid** | `geom_deg` | `max(20°, geom_deg)` | `max(min_deg, geom_deg)` | Wczesne oderwanie przedniego obiektu nie przyspieszy ani nie zatrzyma tilta zanim puści tylny obiekt. |
| **Wiele stref (`zones >= 2`) — podpory (`mono < 0.15`, bez Auto-Slow)** | `max(20°, 0.75 * geom_deg)` | `max(20°, 0.75 * geom_deg)` | `max(min_deg, geom_deg)` | Same podpory szybciej przechodzą w `nopeel`/`vfast`, zachowując pełne `geom_deg` dla hamowania. |
| **Brak obrazu (`valid == 0`)** | `128°` | `128°` | `128°` | Konserwatywny fallback bezpieczeństwa. |

---

### D. Detektor separacji (`sgpeel.c`) — 3 ścieżki + `sec_pull`

W każdej próbce siły `g = (raw - base_raw) / k` (odrywanie to wartości **ujemne**):
1. **Ścieżka 1 — Realny peel (`peak_sep = 1`):**
   - Siła przekroczyła próg: `-layer_min_g >= peak_min`.
   - Odbicie od minimum wynosi co najmniej `rebound_pct` (domyślnie `35%`, ustawiane w GUI) przez **`NRISE` kolejnych unikalnych próbek** (`4` przy 40 Hz ≈ 100 ms; `2` przy 5 Hz ≈ 400 ms).
   - *Dodatkowa ścieżka `buoy_hold`:* jeśli pik jest tuż nad progiem (`peak_min .. 2 * peak_min`), nie pogłębia się już od `>= 20°` i odbił o `>= 15%` przez `NRISE` próbek — uznajemy powolny spływ wyporności za separację.
   - W chwili potwierdzenia zapisujemy `sep_deg = deg` i `sep_min_g = layer_min_g`.
2. **Ścieżka 2 — Brak peelu (`nopeel = 1`):**
   - Kąt dotarł do `nopeel_deg`, a `-layer_min_g < peak_min`.
   - Zapisujemy `sep_deg = deg` i `sep_min_g = layer_min_g`.
3. **Ochrona wtórnego odrywania (`sec_pull`):**
   - Jeśli **po** potwierdzeniu separacji siła nagle spadnie o ponad `150 g` głębiej niż `sep_min_g` (i przekracza `peak_min`) — `sec_pull = 1`.
   - Dopóki trwa `sec_pull`, **zablokowane są zarówno hamowanie Dynamic Tilt, jak i `Snap-off burst`**.
   - `sec_pull` zwalnia się dopiero po pełnym ponownym odbiciu przez `NRISE` próbek — wtedy `sep_deg` przesuwa się na nowy kąt, żeby zachować pełne `follow_through`.

---

### E. Przyspieszenie `vfast`, `Snap-off burst` i hamowanie `stop_target`

1. **Planowany kąt hamowania (`sp_det_stop_target`):**
   ```
   stop_target = max(gate_deg, sep_deg + follow_deg)
   ```
   Ponieważ używamy `sep_deg` (faktyczny kąt separacji), a nie `vfast_deg`:
   - na wielostrefowej warstwie, która puściła przy `20°` przy `geom_deg = 58°`, hamowanie startuje przy **`58°`** (bez marnowania dodatkowych `+12°` za bramką),
   - jeśli tylny obiekt puścił późno (np. przy `62°`), hamowanie czeka pełne `62° + 12° = 74°`.
   - Rampa hamowania `VMAX = 0` na TMC5130 dokłada ok. `2.5–3.0°` drogi hamowania.
   - Jeśli `stop_target >= 134°` (`140° - 6°`), hamowanie jest pomijane (nie opłaca się hamować 6° przed końcem).
2. **Mądre ograniczenie `vfast` blisko hamowania (`sp_handle_ev`):**
   - Jeśli do `stop_target` zostało `<= 45°`, a Dynamic Tilt jest aktywny:
     - przy `start_ds >= 49.5 °/s` lub `<= 12°` do stopu → **pomijamy `vfast`** (brak bezsensownego szarpnięcia tuż przed hamowaniem),
     - w przeciwnym razie ograniczamy `vfast` do **`50 °/s`**.
   - Gdy silnik faktycznie dostanie wyższe `R_VMAX`, ustawiane jest `vfast_boosted = 1`, co **zamraża `pre_vfast_min_g`** — dzięki temu późniejszy pik oporu hydrodynamicznego nie psuje regulatora Dynamic Lift.
3. **Opcjonalny `Snap-off burst` (`cfg.snap = 1`):**
   - Na `12°` przed `stop_target` (tylko jeśli `!sec_pull`) podaje na krótko pełne `vfast`, żeby „strzepnąć” resztkę żywicy/błonki przed hamowaniem.
   - Funkcja `sp_det_mark_snap()` zamraża `reb_end` (telemetria odbicia sprzed zrywu) i `pre_vfast_min_g` (ochrona Dynamic Lift).
4. **Bezpieczny powrót po skróconym tilcie (`sp_short_pend`):**
   - Po zatrzymaniu w `actual` kroków wpisujemy `actual` do `axis->cur_steps` (`+0x50`) w pamięci `chitu` i ustawiamy `sp_short_pend = 1`.
   - Jeśli profil powrotu jest 2-stopniowy i jego kąt przełączenia jest większy niż `actual`, `t_move()` przechwytuje błędny ruch „w dół” (etap 1) i puszcza od razu czysty powrót etapu 2 do `0°`.

---

### F. Dynamic Lift (`sgdl.c`) — jak dobiera prędkość na kolejną warstwę

Regulator trzyma mnożnik `f` (`0.001 .. 1.0`), z którego wylicza prędkość startową:
`start_ds = clamp(base_ds * f, 10 °/s, base_ds)`.

#### Przed ruchem (`dl_ctl_geom`, feed-forward z geometrii warstwy):
1. **Soft-handoff na przejściu prędkości (np. warstwa `N -> N+1`):** gdy `base_ds` rośnie o `> 15%` (np. z `20` na `70 °/s`), przelicza `f` tak, by **1 warstwę próbną** pojechać tą samą fizyczną prędkością co poprzednio (`mode = 3`). Jeśli siła będzie niska (`< 55% limit`), natychmiast odblokowuje pełne `f`.
2. **Auto-Slow (`auto_slow = 1`, dla `layer > N`):** gdy efektywne pole monolitu `eff = cm2 * (0.25 + 0.75 * mono)` skoczy o `>= 5 cm²` **i** `> 1.8×` **i** `chord_mm >= 5 mm` (przejście podpory → płaska bryła), obniża **tylko `start_ds`** do `min(20 °/s, 0.5 * cur)` na maks. 3 warstwy (`mode = 3`, z miękkim powrotem 70% → 85%).
3. **Klasyczny area-guard (gdy Auto-Slow wyłączone):** skaluje `f` przez `sqrt(prev_eff / eff)` przy skoku `> 1.8×`.

#### Po ruchu (`dl_ctl_update`, pętla zamknięta z `peak_g = pre_vfast_min_g`):
- **Early-exit z Auto-Slow / soft-handoff:** jeśli `peak_g < 55% limit`, natychmiast kasuje resztę ogona Auto-Slow i wraca do zapisanego `f`. Jeśli `peak_g >= 75% limit`, oddaje stery normalnej pętli zamkniętej.
- **Za mocno (`peak_g > limit`, `mode = 1`):** natychmiastowy krok w dół `f *= clamp(0.88 * limit / peak_g, 0.35, 0.90)` (jedna warstwa wystarcza, żeby wrócić pod limit).
- **W pasmie docelowym (`75%..100% limit`, `mode = 0`):** trzyma `f` idealnie stałe (zero oscylacji piłokształtnych).
- **Poniżej pasma (`peak_g < 75% limit`, `mode = 2`):**
  - przy realnym peelu: łagodny wzrost `+6%` na warstwę aż do `100%` `base_ds`,
  - przy `nopeel` (cienkie podpory): wzrost `+6%` zatrzymywany na **`35%` `base_ds`** (żeby puste podpory nie rozpędzały startu na ślepo przed niespodziewaną wyspą).

---

## 4. Ściągawka do czytania `peel_log.csv`

| Kolumna | Co oznacza | Na co zwracać uwagę |
|---|---|---|
| `kind` | `sep` (realny peel), `nopeel` (poniżej `peak_min`), `none` (brak potwierdzenia do 140°) | `none` na L2 (docisk bazowy) jest normalne; `none` powyżej L15 oznacza zbyt wysoki `rebound %` lub brak oderwania. |
| `peak_g`, `peak_deg` | Największe ujemne obciążenie warstwy i kąt jego wystąpienia | Porównuj z `cfg_pmin` i limitem Dynamic Lift (`DYNLIFT`). |
| `sep_deg` | Faktyczny kąt potwierdzenia `peak_sep` lub `nopeel` | Zawsze `<= stop_deg`. Dla `zones >= 2` pokazuje prawdziwy moment separacji (niezależnie od `geom_deg`). |
| `geom_deg`, `gate_deg` | Kąt z geometrii warstwy oraz aktywna dolna bramka hamowania | Dla `zones == 1` zwykle `gate_deg = min_deg (45°)`; dla `zones >= 2` `gate_deg = max(min_deg, geom_deg)`. |
| `stop_deg` | Faktyczny kąt zatrzymania tilta | Powinien wynosić ok. `max(gate_deg, sep_deg + follow) + 2.5..3°` (droga hamowania). |
| `reb_end` | Procent odbicia siły od piku (zamrożony przed `snap`) | Powinien być dodatni i zwykle `>= cfg_reb` dla `sep` (lub `>= 15%` dla `buoy_hold`). |
| `cfg_pmin` | Aktywny próg `peak_min` na tej warstwie (z wypornością) | Przy niskim Z (zanurzona płyta) wyższy niż `0.27 * PLATE`, po wynurzeniu spada do `0.27 * PLATE`. |
| `start_ds` | Prędkość startowa tilta (`°/s`) dobrana przez Dynamic Lift | Powinna płynnie rosnąć `+6%`/warstwę gdy `peak_g < 75% limit`, stać w `75..100%` i spadać tylko przy `peak_g > limit` lub Auto-Slow. |
| `cm2`, `ymax`, `zones`, `chord_mm`, `mono` | Geometria warstwy z `sglayer.c` | `mono ≈ 0` = cienkie podpory, `mono = 1` = pełny monolit (`chord >= 20 mm`). |
