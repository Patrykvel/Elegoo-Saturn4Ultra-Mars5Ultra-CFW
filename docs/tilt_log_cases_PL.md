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
