**Język:** [English *(primary)*](plan_tilt_physics_v2.1.md) · Polski | [Mapa docs i protokół zmian](../tilt_physics_notes_PL.md) | [Plan bazowy v2.0](plan_tilt_physics_v2_PL.md) | [Baza przypadków z logów](../tilt_log_cases_PL.md)

# Tilt Physics v2.1 — plan ulepszeń, drabinka presetów i kalibracja bloomingu

**Status:** Projekt / przed wdrożeniem C (`v1.5.6`, baza `5f2e555`)  
**Targety:** 6/6 (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`)  
**Powiązane dokumenty:** [`../tilt_physics_notes_PL.md`](../tilt_physics_notes_PL.md) · [`plan_tilt_physics_v2_PL.md`](plan_tilt_physics_v2_PL.md) · [`../tilt_log_cases_PL.md`](../tilt_log_cases_PL.md) · [`../dynamic_tilt.txt`](../dynamic_tilt.txt) · [`../dynamic_wait.txt`](../dynamic_wait.txt)  
**Docelowe moduły C:** [`sgauto.h`](../../mods/src/sgtap/sgauto.h), [`sgdl.c`](../../mods/src/sgtap/sgdl.c), [`sgpeel.c`](../../mods/src/sgtap/sgpeel.c), [`sgcurve.h`](../../mods/src/sgtap/sgcurve.h), [`sgtilt.c`](../../mods/src/sgtap/sgtilt.c), [`sgwait.c`](../../mods/src/sgtap/sgwait.c)

> **Zasada nadrzędna:** przed każdą zmianą kodu wykonaj [obowiązkowy protokół przed zmianą](../tilt_physics_notes_PL.md#obowiązkowy-protokół-przed-każdą-większą-zmianą-algorytmu-tilt). Żadna zmiana progów nie trafia do `v1.5.x` bez testów hostowych ASan/UBSan i porównania `PRZED → PO` w **Tilt Sim Lab (Test A/B)** / `log_audit.py --sim`.

---

## 1. Cel v2.1 i diagnoza z realnych wydruków (`v1.5.4–v1.5.6`) + patenty/fizyka

Analiza 26 sesji `peel.csv` (w tym `auto_mode_test` 28/29/30.12, bieżącego `DD_Pumpkin_Lychee` `L1–L1037`, `KorokDiorama-figures` i społecznościowego `Aaliyah_and_Oliver_Plate_1`) oraz literatury/patentów z [`plan_tilt_physics_v2_PL.md`](plan_tilt_physics_v2_PL.md#51-co-mówi-literatura-naukowa-i-inżynieria-branżowa) wskazuje pięć konkretnych problemów obecnego `v2.0`:

### 1.1 Drabinka presetów względem stocka (`72°/s` Normal / `144°/s` Fast)
- Fabryczny Saturn 4 Ultra nie ma prędkości niższej niż `72°/s` (Normal), a Fast jedzie stałe `144°/s` przez pełne `140°` skoku bez ochrony tensometru.
- Obecny `Delicate` (`50°/s`) jest sztucznie wolniejszy od stock Normal na lekkich warstwach mimo zamkniętej pętli 40 Hz.
- Obecny `Fast` (`100°/s`, `lim_max = 8000 g`, `min_deg = 44°`, `DW = 0,5 s / 0,5 s`) różni się od `Balanced` (`80°/s`, `8000 g`, `44°`, `0,5 s / 0,5 s`) w niewielkim stopniu i w praktyce zachowuje się jak `Balanced`.

### 1.2 Adhezja statyczna (Wu et al. 2017 CZM) i dwa zatory Dynamic Lift
- Z modelu strefy kohezyjnej (CZM) dla uchylnej kuwety i pomiarów użytkownika wynika, że **~75–85% siły odrywania to adhezja statyczna $F_{\text{static}}$**:
  - `auto_mode_test` (`28.12` vs `29.12`, oba stara FEP, `n=721`): wzrost `S1` z `60,8 → 100°/s` podniósł `peak_g` tylko o `+22,5%` (wykładnik $\alpha \approx 0,40$).
  - Przełączanie profili w tym samym wydruku (`29.12`, `L1150–1170`): skok `50 → 100°/s` dał tylko ~`+10%` piku.
- **Zator #1 — Post-raft climb stall (`DD_Pumpkin L16–L158`):** na czystych podporach (`8,2 cm²`, stara Anycubic Standard) `S1` utknęło na **`22–29°/s` przez ponad 140 warstw** — poniżej własnego `static_floor = 40°/s` (`Fast`). Przyczyna: anti-windup w [`sgdl.c:511-522`](../../mods/src/sgtap/sgdl.c#L511-L522) uczy bazę dopiero od `c->f >= 0.85` i działa wyłącznie przy spadku z wysokiej prędkości, a nie przy wspinaniu z `10°/s` po rafcie.
- **Zator #2 — Deadband stall (`DD_Pumpkin L351–L463`):** martwa strefa `band_lo = (c->f < 0.70 ? 0.95 : 0.82) * lim` ([`sgdl.c:472`](../../mods/src/sgtap/sgdl.c#L472)) zamroziła `Fast` na **`78,5°/s` przez 113 warstw** przy sile `6,6–7,1 kg` (ponad `1 kg` pod limitem `8,0 kg`, `chatter = 0–2 g`).

### 1.3 Prawo Stefana ($F \propto \eta R^4 / h^3$) i 4 sprężyny poziomowania (Mrázek)
- **`LOW_Z_FAST_RETURN` na każdym z 3 ostatnich wydruków:** `KorokDiorama L38–48`, `auto_mode_test L39–53`, `DD_Pumpkin L44–56`. Gdy `Z < 4 mm`, promieniem $R$ w prawie Stefana jest **cała płyta robocza**, nie same podpory (`0,1 cm²`). Zbyt szybki `Return S2` ściska 4 sprężyny poziomowania (`squish 3,5–4,8 kg`), a potem `Dynamic Wait` płaci za to pauzami `10–45 s/warstwę` (`13,1 min` na `L16–50` dyni, 8× `Max wait = 45 s`).
- **Odwrotny problem w czystym korpusie (`Z >= 5 mm`, `squish < 400 g`):** czas poza ekspozycją zjadają przede wszystkim `Dynamic Wait` (`34,9 min` na `auto_mode_test`, 61% warstw korpusu na podłodze `≤0,75 s` mimo `t_tail = 140 ms`) i `Return S2` (`14,6 min`, hamowanie już od `20–30°`), a nie `Release S1` (`22,4 min`).

### 1.4 Progresywne odklejanie i aktywny reflow (Prusa SL1S + Wu et al.) vs bug `staggered_multi`
- Kuweta uchylna sama miesza żywicę podczas ruchu, więc nadmiarowy skok po oderwaniu nie poprawia napływu (dzisiejsza mediana zapasu `stop_deg - sep_deg` to `27–29°`).
- **Bug progowy w [`sgpeel.c:704`](../../mods/src/sgtap/sgpeel.c#L704):** warunek `staggered_multi` (`max_island_ymax < ymax - 0.08`) wymuszał na `DD_Pumpkin` bramkę **`MULTI_GATE = 74°` przez 466 warstw (`L200–666`)**, bo za wielką skorupą `13,3 cm²` (`y = 0,89`) stało kilka drobnych podpór na `y = 0,97`. Na `L666 → L667` przesunięcie o ~`0,1 mm` zbiło `stop_deg` z **`75,6°` na `50,3°`** (`MIN_ANGLE`), po czym kolejne **370 warstw** odrywało się idealnie czysto (`chatter 0–1 g`, `pull_guard = 0`).

### 1.5 Ścinanie boczne i skręcanie (Formlabs `US 10,201,963`, `10,926,457`, `11,590,689` + `KorokDiorama`)
- Główną wadą uchylnej kuwety jest **niesymetryczne ścinanie boczne i moment gnący (*lateral shear / twist*)** na smukłych obiektach i cienkich podporach.
- **Warunek bezpieczeństwa** przed podniesieniem `S1` do `100–128°/s`:
  1. Skalibrować martwy próg `SGCURVE_F_CHATTER` (obecnie `max(90 g, 0,12 * peak_g) = 264 g` nie zadziałał w `KorokDiorama` przy 102 warstwach drgań `11–36 g`).
  2. Zablokować rampę `c->f *= ramp` w `sgdl.c` po `WORK_DROP` / `SHAPE_SHIFT` przy stałym `cm2`, żeby częściowe naderwanie nie nakręcało prędkości.

---

## 2. Fizyka bloomingu i protokół kalibracji `Dynamic Wait` (Etap 0)

Dziś dokładna wartość graniczna `dw_grad` w `g/s` jest zachowawczym szacunkiem. Aby przestać zgadywać, opieramy kalibrację na modelu wypływu bocznego spod rozprężających się sprężyn stołu:

### 2.1 Wzór prędkości wypływu bocznego
$$v_{\text{bok}} \approx \frac{R}{2\,h} \cdot \frac{1}{k}\left|\frac{dF}{dt}\right|$$

gdzie $R$ to promień wyspy, $h$ to grubość warstwy, $k \approx 20\text{–}50\text{ g/µm}$ to zastępcza sztywność układu (4 sprężyny + rama Z), a $\left|\frac{dF}{dt}\right|$ to bieżący spadek siły `squish`.

- Dla `h = 35 µm` i litej ściany dyni (`R ≈ 20 mm`): mnożnik $\frac{R}{2h} \approx \mathbf{285}$ — nawet `1 µm` osiadania w trakcie UV wypycha żywicę poziomo na ~`0,28 mm` (`12–15 px`, widoczny blooming).
- Dla samych podpór (`R ≈ 1 mm`): mnożnik $\frac{R}{2h} \approx \mathbf{14}$ (**20× mniej**), a powierzchnia podpór jest usuwana.

### 2.2 Surowe krzywe `wait_bins` (co `100 ms`) z `DD_Pumpkin_Lychee`

| Warstwa | Geometria | `squish_g` | Obserwacja z surowej krzywej `wait_bins` / CSV | Wniosek |
|---|---|---:|---|---|
| **`L25`** | podpory `isl = 0,1 cm²`, `Z = 0,88 mm` | `4934 g` | Realny spadek: `@5s +1289 g (−252 g/s)` → `@15s +409 g (−35 g/s)` → `@30s +90 g (−13 g/s)`, koniec **`38,9 s`** | Siła realnie opadała, ale dla samych podpór czekanie do `4–8 g/s` było niepotrzebne |
| **`L100`** | podpory `isl = 0,1 cm²`, `Z = 3,5 mm` | `873 g` | `873 → 195 → 3 → 0 g` — płaskie już po **`0,2 s`** | Reszta do `0,7 s` to wyłącznie podłoga `dw_min / dw_win = 0,5 s` |
| **`L250`** | ściana `18,9 cm²` (`isl = 11,4`) | `710 g` | Przy `+3,2 s` wciąż `+14 g` (`−20 g/s`), koniec **`4,58 s`** | Realny wypływ; wymaga wyznaczenia progu $C_{\text{bloom}}$ |
| **`L500`** | ściana `17,6 cm²` (`isl = 14,6`) | `431 g` | `@0,5s +43 g (−100 g/s)` → `@1,0s +16 g` → `@1,5s +1 g`, koniec **`1,95 s`** | Realny wypływ przez pierwsze `1,0–1,5 s` |
| **`L750`** | ściana `15,0 cm²` (`isl = 12,9`) | `245 g` | `+1 g` już po **`0,8 s`** | Szybkie wyciszenie w cieplejszej żywicy |
| **`L920`** | ściana `21,6 cm²` (`isl = 12,4`) | `418 g` | `@0,5s +90 g (−150 g/s)` → `@1,0s +46 g` → `@1,5s +16 g` → `@2,2s +2 g`, koniec **`2,75 s`** | Kandydat do skrócenia o ~`40%`, jeśli próg bloomingu to `15–30 g/s` |

### 2.3 Wynik testu kalibracji progu bloomingu (Etap 0 — wykonany 2026-12-31)
- **Generator / automatyzacja:** `python3 tools/gen_blooming_test.py` → [`out/blooming_test/blooming_cal_45x45x16mm.stl`](../../out/blooming_test/blooming_cal_45x45x16mm.stl) (`45×45×16,0 mm`, `458` warstw @ `35 µm`, pełny przekrój `~20 cm²`, dolna fazka `1 mm`, 5 nacięć znacznikowych `L50/131/211/291/371`), sterowany automatycznie przez [`tools/blooming_auto.py`](../../tools/blooming_auto.py).
- **Warunki (*worst-case*):** `s4u12k_revB` (40 Hz), stara ~5-letnia **`Anycubic ECO UV Resin`**, nowa FEP, log `20261231_121923_8c249512_blooming_cal_45x45x16mm.lumen.csv.gz`.

![Kalibracja bloomingu — 5 pasów dw_grad](../images/blooming_cal_45x45x16mm_annotated.svg)

| Pas (nacięcie) | Próg | `wait` med | `squish` | `exp_g0` | Realne `dF/dt` | Ocena wizualna ścianki |
|---|---|---:|---:|---:|---:|---|
| `L1–49` *(baza + fazka)* | `5 g/s` | `25,45 s` | `4142 g` | `593 g` | `6,4 g/s` | Czysta baza, brak zniekształceń |
| **Pas 1:** `L50–130` | **`5 g/s`** | `22,82 s` | `2080 g` | `349 g` | **`6,3 g/s`** | **Referencja — 100% równy mat** |
| **Pas 2:** `L131–210` | **`15 g/s`** | `10,93 s` | `1737 g` | `206 g` | **`16,5 g/s`** | **Zero bloomingu** (tylko minimalna zmiana odbicia światła; `wait` **−52%**) |
| **Pas 3:** `L211–290` | **`30 g/s`** | `6,53 s` | `1534 g` | `355 g` | **`32,9 g/s`** | Gładka ścianka bez nadlewki, lekka zmiana połysku (`wait` **−71%**) |
| **Pas 4:** `L291–370` | **`60 g/s`** | `3,80 s` | `1329 g` | `456 g` | **`73,2 g/s`** | Wyraźniejszy połysk krawędzi, blisko granicy, wciąż bez piany (`wait` **−83%**) |
| **Pas 5:** `L371–457` | **`DW OFF`** | `0,06 s` | — | `3125 g` | *(brak waitu)* | **Ciężki blooming** — chropowata, żelowa nadlewka na całej ściance |

- **Wniosek kalibracyjny ($C_{\text{bloom}}$):** na litym bloku `45×45 mm` w gęstej żywicy fizyczny blooming pojawia się dopiero **powyżej `60 g/s`**, a **`15 g/s`** (Pas 2) jest całkowicie czysty. Daje to bezpieczną drabinkę dla litych ścianek (`40 Hz`): **`Delicate` `4,2–6,0 g/s`** (Pas 1), **`Balanced` `7,0–10,0 g/s`** (Pas 1–2), **`Fast` `11,2–15,0 g/s`** (Pas 2).

### 2.4 Docelowa reguła *Geometry-Aware Wait* (wdrożona w Etapie 2)
- **Raft (`in_raft`):** bez zmian, pełny rygor (`dw_min = 2,0 s`, `dw_max = 60 s`).
- **Czyste podpory poza raftem (`!in_raft && max_isl_cm2 < 0,5`):** próg `dw_grad` **`2,5–3×` luźniejszy** (płynne przejście w `0,5..1,5 cm²`, z bezpieczną klamrą) — ucina 35–45-sekundowe pauzy na `L16–30`.
- **Lite ściany (`max_isl_cm2 >= 1,5`):** `Delicate` `2,5→3,6 g` / `0,6 s` (`4,2–6,0 g/s`), `Balanced` `3,5→5,0 g` / `0,5 s` (`7,0–10,0 g/s`), `Fast` `4,5→6,0 g` / `0,4 s` (`11,2–15,0 g/s`) + w `Fast @ 40 Hz`: `dw_win = 0,4 s / dw_min = 0,4 s`.

---

## 3. Zarys algorytmu Tilt Physics v2.1 (6 modułów docelowych)

### 3.1 Nowa drabinka presetów

| Parametr | `v2.0 (v1.5.6)` Bal / Fast | **v2.1 Delicate (`0`)** | **v2.1 Balanced (`1`)** | **v2.1 Fast (`2`)** |
|---|---:|---:|---:|---:|
| **`Release S1`** *(baza)* | `80 / 100°/s` | **`72°/s`** | **`100°/s`** | **`128°/s`** |
| **`Release S2`** *(vfast)* | `136 / 144°/s` | **`120°/s`** | **`140°/s`** | **`144°/s`** |
| **`stress_g`** | `400 / 540 g/cm²` | **`320 g/cm²`** | **`480 g/cm²`** | **`640 g/cm²`** |
| **Sufit `lim_max` (S4U / M5U)** | `8,0 / 5,0 kg` | `8,0 / 5,0 kg` | **`8,5 / 5,5 kg`** | **`10,0 / 6,5 kg`** |
| **DL `band_lo` (`f >= 0,7`)** | `0,82 × lim` | `0,82 × lim` | **`0,86 × lim`** | **`0,90 × lim`** |
| **DL `step_up`** | `1,08` | `1,06` | `1,08` | **`1,12`** |
| **`Return S2` (light → solid)** | `96→50 / 120→56°/s` | **`72→42°/s`** | **`108→56°/s`** | **`128→68°/s`** |
| **`DW` 40 Hz (`win / min / grad`)** | `0,5 / 0,5 / 2,5–4,0 g` | **`0,6 / 0,7 / 2,5→3,6 g`** | **`0,5 / 0,5 / 3,5→5,0 g`** | **`0,4 / 0,4 / 4,5→6,0 g`** |
| **`DW` 5 Hz (`win / min`)** | `1,0 / 1,0 s` | `1,2 / 1,2 s` | `1,0 / 1,0 s` | `1,0 / 1,0 s` |

**Pliki C do synchronizacji przy wdrożeniu:** [`sgauto.h`](../../mods/src/sgtap/sgauto.h) (presety, `lim_max`, DW), [`sgdl.c`](../../mods/src/sgtap/sgdl.c) (`band_lo`, `step_up`), [`sgtilt.c`](../../mods/src/sgtap/sgtilt.c) (w tym `base_r1_preset` w wywołaniu `dl_ctl_update_auto` oraz `man_cfg` / `Load *` w WebGUI).

### 3.2 Dynamic Lift ([`sgdl.c`](../../mods/src/sgtap/sgdl.c) + [`sgtilt.c`](../../mods/src/sgtap/sgtilt.c))
- Przekazanie per-preset `band_lo` (powyżej `f = 0,70`) oraz `step_up` (`1,06 / 1,08 / 1,12`).
- **Naprawa anti-windup przy wspinaniu po rafcie:** jeśli po rafcie prędkość wisi poniżej `static_floor = 40%` presetu, `clean_aw == 1` (`chatter == 0`, brak `OVERHANG`/`SUC_GUARD`) i `peak_g <= 1,08 * lim_eff`, pozwolić na dojście do `static_floor` (usuwa 140-warstwowy zator `L16–158`).
- **Blokada rampy po uszkodzeniu:** przy stabilnym `cm2` nie wykonywać `c->f *= ramp`, gdy `sgcurve.h` zgłosiło `WORK_DROP` lub `SHAPE_SHIFT` (usuwa pętlę z `KorokDiorama L1706–1765`).

### 3.3 Ochrona przed skręcaniem / drganiami podpór ([`sgcurve.h`](../../mods/src/sgtap/sgcurve.h) + [`sgauto.h`](../../mods/src/sgtap/sgauto.h))
- Kalibracja `SGCURVE_F_CHATTER`: zamiast sztywnego `max(90 g, 0,12 * peak_g)` wprowadzić próg relatywny do własnego EMA `chatter_g` (podłoga ~`14–15 g` lub `1,2% peak_g`), aby `wave_chat_lvl` w `sgauto.h` realnie reagował na wibracje podpór przed zerwaniem.
- Cecha wyprzedzająca `support_stretch` (`d(sep_deg)/dL > 0` przy `d(peak_g)/dL < 0` i stałym `cm2`) — zaplanowana pod ML / v2.2.

### 3.4 Podział `Return S2` wg prawa Stefana ([`sgauto.h`](../../mods/src/sgtap/sgauto.h))
- **Przyczyna w `v1.5.6`:** tłumienie `(5 - z_mm) / 4` osłabiało ochronę już na `Z = 3,5 mm` do `0,375`, strażnik `last_squish_g` ruszał dopiero od `3500 g`, a dla rzadkiej żywicy (`visc_idx < 1,0`) mnożnik `v_clamped >= 0,85` dodatkowo przyspieszał `Return S2`.
- **Low-Z (`Z < 4,0 mm`):** pełna waga `z_w = clamp(5 - z_mm, 0, 1)` (`1,0` dla `Z ≤ 4,0 mm`), `sq_u = clamp((last_squish_g - 1400) / 1000, 0, 1)`, blokada przyspieszania `v_clamped < 1,0` przy `last_squish_g > 1800 g` oraz płynny próg hamowania `sq_thr = 3500 - 1300 * clamp(5 - z_mm, 0, 1)` (`2200 g` dla `Z ≤ 4,0 mm`, płynne przejście do `3500 g` przy `Z = 5,0 mm`) **niezależnie od `max_isl_cm2`** — usuwa `LOW_Z_FAST_RETURN` i skraca pauzy `L16–50`.
- **Czysty korpus (`Z >= 5,0 mm && last_squish_g < 400 g`):** obniżyć kąt przejścia `ret_ang` z `20–30°` do **`16–18°`** i korzystać z szybszego `Return S2` z tabeli 3.1.

### 3.5 Naprawa `staggered_multi` / `MULTI_GATE` ([`sgpeel.c:704`](../../mods/src/sgtap/sgpeel.c#L704))
- Wyjątek dla pojedynczej dominującej wyspy z drobnym ogonem podpór z tyłu: gdy `max_island_cm2 >= 0,65 * cm2` oraz `((cm2 - max_island_cm2) < 1,5 cm² || ((cm2 - max_island_cm2) < 2,5 cm² && (ymax - max_island_ymax) <= 0,16))`, liczyć bramkę z geometrii głównej wyspy zamiast podbijać `MULTI_GATE` do `74–75°` przez pojedynczą podporę na `y = 0,97` (zachowuje pełną bramkę `MULTI_GATE` dla odległej tylnej części stałej, a usuwa uskok `L666 → L667` na dyni).

### 3.6 `Dark Cure` (`Wait After Cure`, Prusa SL1S / Mrázek)
- Domyślnie **`OFF`** (na `1600` warstwach dokładałoby `~8–10 min`). Rozważyć jako opcję wyłącznie, gdyby testy `128°/s` wykazały rozrywanie świeżej („zielonej”) warstwy.

### 3.7 Wagi `visc_idx` (hipoteza `60/30/10` vs `50/25/25`)
- **Test offline wykonany** na `DD_Pumpkin v2.0`, `DD_Pumpkin v2.1` i `auto_mode_test`:
  - mediany `Body` niemal identyczne (`0,941/0,941`, `0,855/0,853`, `0,807/0,800`);
  - `MidZ (5–15 mm)` dla gęstej żywicy minimalnie bardziej czułe (`+0,018`: `1,311→1,329`, `1,245→1,263`);
  - końcowy odczyt mniej obciążony `wait_s` (`0,635→0,608`, `0,741→0,728`, `0,621→0,583`).
- Czyste odwiązanie pomiaru lepkości od zmian `dw_grad`; **wdrożone (`60/30/10`) w Etapie 4** w `sgauto_update_viscosity()`.

### 3.8 Fizyczny model minimalnego kąta napływu + lookahead następnej warstwy ([`sgpeel.c`](../../mods/src/sgtap/sgpeel.c), [`sgauto.h`](../../mods/src/sgtap/sgauto.h), [`sgtilt.c`](../../mods/src/sgtap/sgtilt.c), [`sglayer.c`](../../mods/src/sgtap/sglayer.c))
- **Motywacja (follow-up po PR #57):** pierwotne skalowanie przez `%` powierzchni LCD (`0,24 × LCD_AREA_CM2`) ze skokowym progiem `LARGE_PART = 140°` miało trzy wady fizyczne:
  1. Ta sama bryła `29 cm²` dostawała `140°` na Mars 5 Ultra vs `~57°` na Saturn 4 Ultra 12K (stosunek powierzchni `2,25×`, mimo że fizyczna głębokość ramienia kuwety różni się o `1,58×`: `77,76 mm` vs `122,88 mm`).
  2. Skokowy próg (cliff) przy `24%` LCD dawał uskok rzędu `+55..68°` na zmianie pola o `0,3 cm²`.
  3. Liniowe skalowanie po polu $A$ i kącie $\theta$ zamiast promienia napływu $R \propto \sqrt{A}$ i rzeczywistej szczeliny korbowodu $h \propto 1 - \cos\theta$.
- **Wspólny wzór fizyczny (Full Auto + Manual `peel auto 1`):**
  - Promień równoważny największej wyspy: $R_{\text{mm}} = 10\sqrt{A_{\text{isl}}/\pi}$.
  - Wymagana szczelina napływu żywicy: $h_{\text{need}} = 0,15 + 0,045 \cdot R_{\text{mm}}\ [\text{mm}]$ (w Full Auto dodatkowo mnożona przez $1 + 0,25 \cdot \text{clamp}(\text{visc} - 1,20,\ 0,\ 1)$, ponieważ czas napływu $\tau \propto \eta/h^3$).
  - Pełna fizyczna szczelina kuwety w punkcie $y$ (ok. `3°` pochylenia kuwety przy `140°` korbowodu): $h_{\max}(y) = 0,077 \cdot \text{SG\_LCD\_MM\_H} \cdot (1 - 0,68\,y)$, gdzie `SG_LCD_MM_H` = `77,76 mm` (M5U), `118,37 mm` (S4U 16K), `122,88 mm` (S4U 12K).
  - Wymagany kąt korbowodu: $\theta = \arccos\!\bigl(1 - (1 - \cos 140^\circ)\cdot h_{\text{need}} / h_{\max}(y)\bigr)$, płynnie aż do `134°` (`LARGE_PART` / pełne `140°` przy `frac >= 0,96`, **zero cliffa**), z podłogą `44/48°` (Full Auto) lub `min_deg` użytkownika (Manual).
- **Lookahead następnej warstwy (`sglayer_seq` + `sp_det_next_geom`):** aktywny w **obu trybach** (Full Auto i Manual `peel auto 1`). Gdy podczas zrywania warstwy `N` przyjdzie po SPI ramka warstwy `N+1`, `sp_poll` przelicza `sp_auto_gate` dla `N+1` i może podnieść (nigdy obniżyć) bramkę kąta przed hamowaniem.
- **Wynik bramki A/B w Tilt Sim Lab (3 realne modele × 3 presety, `0` `early_stop`, `0` `overload`):**
  - `auto_mode_test` (`1634` w.): `0,00 min` zmiany (`94,70 / 78,80 / 76,60 min`).
  - `support_mk16a1_body`: `−0,1 / −0,3 / 0,00 min` (`158,10 / 122,50 / 114,30 min`).
  - `DD_Pumpkin_Lychee` (`3728` w., skorupa przy samym tylnym zawiasie `y = 0,85–0,89`): `+3,5 / +6,4 / +7,4 min` (`+0,7..1,8%` na ~7 h druku) w zamian za realną szczelinę napływu `~1,05 mm` przy zawiasie.
  - Przykładowe kąty dla tej samej bryły `24,9 cm²` (`y = 0,6..0,8`): **M5U `72,9–85,2°`** (zgodne z wydrukiem testowym PR #57), **S4U 12K `56,4–65,2°`** (ta sama fizyczna szczelina `1,42 mm`).

---

## 4. Szacowany bilans czasu na realnych logach `v1.5.6` i wynik druku weryfikacyjnego

| Wydruk | `S1 → 128°/s` | Naprawa DL (`band_lo` / floor / `10 kg`) | Naprawa `MULTI_GATE` | Szybszy `Return S2` (korpus) | `DW 0,4 s` (40 Hz) | **Łącznie** |
|---|---:|---:|---:|---:|---:|---:|
| **`auto_mode_test`** (`1634` w., dziś `130 min`) | `−2,9 min` | `−1,4 min` | `0 min` | `−1,3 min` | `−4,0 min` | **`~−9,6 min`** |
| **`DD_Pumpkin_Lychee`** (`L1–1037` z bieżącego logu) | `−1,2 min` | **`−6,3 min`** | **`−3,7 min`** | `−1,8 min` | `−2,5 min` | **`~−15,5 min`** *(prognoza `3728` w.: `~−35..45 min`)* |

- **Wynik pełnego druku 1:1 (`DD_Pumpkin_Lychee`, `s4u12k_revB`, Full Auto `Fast`, `3721` sklejonych warstw):**
  - Łączny czas (peel span): `344,7 min (5,74 h)` → **`318,3 min (5,30 h)`** (**`−26,4 min` / `−7,7%`** surowo; **`~−32,6 min` / `−9,5%`** po normalizacji `+6,3 min` dodatkowej ekspozycji `126,4 → 132,7 min`, `expo_set 2,0 → 2,1 s`).
  - Fazy: `wait 163,1 → 138,9 min` (**`−24,2 min`**, czysty `wait_s 110,5 → 91,8 min`), `lift 47,8 → 40,1 min` (**`−7,7 min`**).
  - Low-Z (`L15–50`): `788 → 458 s` (**`−42%`**), **`WAIT_MAX: 8 → 0`**, **`LOW_Z_FAST_RETURN: 11 → 0`**, `HIGH_SQUISH ≥3500 g: 50 → 40`.
  - Bezpieczeństwo: **`pull_guard = 0`**, `suction >= 2 = 0`, `WORK_DROP = 0`, `SHAPE_SHIFT = 0`, `brake_dist = 1,90°` przy `128°/s`.

---

## 5. Bramki walidacji i kolejność wdrożenia

- [x] **Etap 0 — Kalibracja i pełne dane:** wykonany test bloomingu 5 pasów (`45×45×16 mm`, `Anycubic ECO UV Resin`, wynik w sekcji 2.3 + [`blooming_cal_45x45x16mm_annotated.svg`](../images/blooming_cal_45x45x16mm_annotated.svg)) oraz uzupełniony pełny log `DD_Pumpkin_Lychee` (`L1–L3728`) w [`../tilt_log_cases_PL.md`](../tilt_log_cases_PL.md).
- [x] **Etap 1 — Poprawki bezpieczeństwa w C:** `SGCURVE_F_CHATTER` (z EMA `chatter_ema`), blokada rampy (`dl_ctl_hold_ramp`) po `WORK_DROP`/`SHAPE_SHIFT`/`CHATTER`, Low-Z Stefan guard (`Z < 4–5 mm`), wyjątek `minor_tail` w `staggered_multi` + testy hostowe ASan/UBSan (`sgautotest`, `sgdltest`, `sgpeeltest`, `sgcurvetest`, `sgheattest`), ARM build `s4u12k_revB` (`AA=1`) i testy **Tilt Sim Lab** (`sil_asan_smoke` + `make test`).
- [x] **Etap 2 — Nastawy v2.1 i *Geometry-Aware Wait*:** nowa drabinka presetów (`320/480/640 g/cm²`, `72/100/128°/s`, `lim_max` S4U `8,0/8,5/10,0 kg` & M5U `5,0/5,5/6,5 kg`), per-preset `band_lo` (`0,82/0,86/0,90`) i `step_up` (`1,06/1,08/1,12`), naprawa anti-windup po rafcie (`dl_ctl_update_auto_ex2`), `ret_ang 16–18°` dla czystego korpusu, *Geometry-Aware Wait* (`4,2–6,0 / 7,0–10,0 / 11,2–15,0 g/s` na litych ścianach + `2,5–3×` luźniej na czystych podporach `< 0,5 cm²`), synchronizacja WebGUI (`Load *`, tooltipy) + testy ASan/UBSan (`5/5`) i ARM build `s4u12k_revB`.
- [x] **Etap 3 — Bramka A/B:** **Tilt Sim Lab (`v2.0 HEAD → v2.1`)** na `DD_Pumpkin_Lychee`, `auto_mode_test`, `support_mk16a1_body`, `suction_test_tower` (× 3 presety): **`0` nowych alertów `HIGH`**, redukcja `MED` (`DD_Pumpkin Fast 2→1`, `auto_mode Delicate 1→0`), zysk czasu `DD_Pumpkin Fast −79,9 min`, `auto_mode Fast −7,0 min` (`Wait −22%`), `Delicate −41,1 min`.
- [x] **Etap 4 — Druk weryfikacyjny 1:1 + poprawki końcowe (M5U / brake seed / chatter corner / `visc_idx`):**
  - [x] test 1:1 i ocena fizyczna OK na `s4u12k_revB` (`DD_Pumpkin_Lychee`, Full Auto `Fast`, `318,3` vs `344,7 min`, `~−32,6 min` po normalizacji ekspozycji, `0` `WAIT_MAX`/`LOW_Z_FAST_RETURN`/`pull_guard`), wpis do [`../tilt_log_cases.md`](../tilt_log_cases.md) / [`../tilt_log_cases_PL.md`](../tilt_log_cases_PL.md) (Przypadek #5) i [`../tilt_physics_notes.md`](../tilt_physics_notes.md);
  - [x] skalowanie progów `last_squish_g` w `sgauto.h` przez `sgauto_sq_scale()` (`1,0` S4U, `0,625` M5U) + `test_m5u_squish_scale()` (S4U + M5U ASan/UBSan);
  - [x] podniesienie `SP_BRAKE_DEFF_INIT` w `sgpeel.c` z `400.0` do `1400.0 deg/s²` (lead `< 2,0°` @ `72°/s`) + weryfikacja `sgpeeltest.c`;
  - [x] poprawka błędu narożnika `chatter` w `sgcurve.h` (`2.0 * min(|df1|, |df2|)`) + test odporności `L457` w `sgcurvetest.c`;
  - [x] wagi `visc_idx` przełączone na `60/30/10` w `sgauto.h`; zaliczone 6/6 testów hostowych ASan/UBSan, ARM build `s4u12k_revB` (`AA=1`) i Tilt Sim Lab (`sil_asan_smoke` + `make test`).
