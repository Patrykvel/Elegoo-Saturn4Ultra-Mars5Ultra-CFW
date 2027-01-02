**Język:** [English *(primary)*](tilt_physics_notes.md) · Polski

# Tilt Physics v2 · Centrum wiedzy i ustalenia

Sprawdzono w kodzie `HEAD` (`v1.5.7` + Tilt Physics v2.2). Przy zmianach nastaw sprawdź przede wszystkim [sgauto.h](../mods/src/sgtap/sgauto.h), [sgdl.c](../mods/src/sgtap/sgdl.c), [sgpeel.c](../mods/src/sgtap/sgpeel.c), [sgcurve.h](../mods/src/sgtap/sgcurve.h), [sgtilt.c](../mods/src/sgtap/sgtilt.c) i [sgwait.c](../mods/src/sgtap/sgwait.c).

## Mapa dokumentacji Tilt Physics (źródło prawdy)

| Zakres | Dokument | Rola |
|---|---|---|
| **Aktualny kod i nastawy** | [sgauto.h](../mods/src/sgtap/sgauto.h) · [dynamic_tilt.txt](dynamic_tilt.txt) · ten plik | Jedyne źródło prawdy o działającym algorytmie `v1.5.7` / v2.2 |
| **Plan kolejnej iteracji v2.1** | [plan_tilt_physics_v2.1.md](plans/plan_tilt_physics_v2.1.md) · [PL](plans/plan_tilt_physics_v2.1_PL.md) | Drabinka presetów, poprawki DL/Stefan/`MULTI_GATE`/chatter i test bloomingu |
| **Roadmapa v2.2** | [plan_tilt_physics_v2.2.md](plans/plan_tilt_physics_v2.2.md) · [PL](plans/plan_tilt_physics_v2.2_PL.md) | Zakończone: normalizacja lepkości `t_tail` po `d_eff`, `visc_idx` w `peel_log.csv`, hamowanie `RAMPMODE=1` i skalowanie M5U |
| **Plan Tilt Physics v2.3** | [plan_tilt_physics_v2.3.md](plans/plan_tilt_physics_v2.3.md) · [PL](plans/plan_tilt_physics_v2.3_PL.md) | Następna iteracja: 2D średnica hydrauliczna $d_{\text{hyd}} = 4A/P$, predykcyjny Lookahead, Z-Control v2 bez narzutu, Partial Detachment, profile $\eta(T)$ i adaptacyjny `wait_after_cure` |
| **Baza przypadków z logów** | [tilt_log_cases_PL.md](tilt_log_cases_PL.md) | Etykietowane okna warstw (*ground truth*) i cechy pod ML / symulator |
| **Specyfikacja bazowa v2.0 + patenty** | [plan_tilt_physics_v2_PL.md](plans/plan_tilt_physics_v2_PL.md) · [EN](plans/plan_tilt_physics_v2.md) | Architektura v2.0, cytowania patentów i literatury (Mrázek, Wu et al., Formlabs, Prusa) |
| **Przewodniki wizualne** | [tilt_physics_v2_PL.pdf](tilt_physics_v2_PL.pdf) · [tilt_algorithm_v2_PL.pdf](tilt_algorithm_v2_PL.pdf) · [tilt_control_guide_PL.md](tilt_control_guide_PL.md) | Materiały poglądowe dla użytkowników |
| **Archiwum historyczne** | [plan_full_auto_tilt.md](plans/plan_full_auto_tilt.md) · [tilt_automation_audit.md](tilt_automation_audit.md) · [wait_test_results_20261106.txt](wait_test_results_20261106.txt) | Wcześniejsze etapy i audyty (nie są źródłem bieżących nastaw) |

## Obowiązkowy protokół przed każdą większą zmianą algorytmu Tilt

1. **Sprawdź kod i znane przypadki:** przeczytaj bieżący kod (`sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgcurve.h`, `sgwait.c`), tę notatkę, [dynamic_tilt.txt](dynamic_tilt.txt) oraz [tilt_log_cases_PL.md](tilt_log_cases_PL.md) — nigdy nie dobieraj progów w ciemno bez weryfikacji `KorokDiorama`, `DD_Pumpkin`, `auto_mode_test` i `Aaliyah`.
2. **Zweryfikuj 5 niezmienników fizycznych:**
   - **Adhezja statyczna (Wu et al. CZM):** ~75–85% `peak_g` nie znika od samego spowolnienia `S1`.
   - **Prawo Stefana ($R^4/h^3$) i 4 sprężyny stołu (Mrázek):** na `Z < 4–5 mm` opór tworzy cała płyta, nie tylko podpory.
   - **Aktywny reflow kuwety (Prusa SL1S):** nadmiarowy skok po oderwaniu nie poprawia napływu żywicy.
   - **Ścinanie boczne / twist (Formlabs):** wyższe `S1` wymaga działającego `chatter` i blokady rampy po `WORK_DROP`.
   - **Blooming:** $v_{\text{bok}} \approx \frac{R}{2hk}\left|\frac{dF}{dt}\right|$ — próg `dw_grad` zależy od promienia wyspy $R$, nie jest stałą dla podpór i ścian.
3. **Testy hostowe i ARM:** dopisz/uruchom hostowe testy C z ASan/UBSan (`sgautotest`, `sgdltest`, `sgpeeltest`, `sgcurvetest`) i sprawdź budowanie ARM `s4u12k_revB`.
4. **Porównanie `PRZED → PO`:** uruchom **Tilt Sim Lab (Test A/B)** lub `tools/analysis/log_audit.py --sim` na całej bibliotece przypadków (`0` nowych alertów `HIGH`, brak regresji na `KorokDiorama` / `suction` / `Aaliyah`).
5. **Aktualizacja dokumentacji:** po zmianie zaktualizuj ten plik, odpowiedni plan w `docs/plans/` oraz (po druku) [tilt_log_cases_PL.md](tilt_log_cases_PL.md).

## Co oznacza zmiana Viscous → Normal przy grzaniu z 30 do 35°C?

**Sama zmiana etykiety nie przełącza presetu ruchu.** Na zrzucie użytkownik zgłosił wahania klasy. Bez logu nie znamy rzeczywistej temperatury żywicy ani zmiany prędkości. W [Phase & Signals](../mods/src/www/js/02_chart.js) rozróżniaj klasę żywicy i ostrzeżenie o spowolnieniu.

| Sygnał | Jak go czytać po zakończeniu początkowej nauki |
|---|---|
| Klasa `visc_cls` | Z Normal do Viscous przy indeksie ≥ 1,36, powrót poniżej 1,24. Przy 1,30 znaczenie ma poprzednia klasa. |
| Flaga `SGAUTO_F_VISC_SLOW` (32) | Korekta Release S2 zaczyna się powyżej 1,35. Przy 1,30 klasa może nadal pokazywać Viscous, choć ta korekta już nie działa. |
| Release S2, odrywanie | Przy indeksie 1,45 mnożnik wynosi 0,97. Przy 1,35 wraca do 1,00. |
| Return S2, powrót | Przy pełnym udziale korekty (`ret_solid_u = 1`) prędkość bazową dzielimy przez indeks ograniczony do 0,85–2,20. Dla 60°/s spadek indeksu z 1,25 do 1,23 daje 48,0 → 48,8°/s. Przy zerowym udziale ta korekta znika. |
| Dynamic Wait | Po rafcie wpływ lepkości na okno i limity oczekiwania narasta w zakresie 1,30–1,45. |

Przykłady izolują jedną korektę przed zaokrągleniem i pozostałymi ograniczeniami. Ruch może zmieniać się skokowo m.in. przez zaokrąglenie prędkości, wykrycie przyssawki lub reakcję na siłę docisku.

## Jak interpretować pomiar

- `visc_idx` jest bezwymiarowym wskaźnikiem z przebiegu siły po powrocie kuwety (zapisywany per warstwa w `peel_log.csv` jako `visc_idx` / `visc_tail_ms` oraz w sesyjnym CSV jako `peel_visc_idx` / `peel_visc_tail_ms`; bez stałego przelicznika na mPa·s).
- Raft i silna przyssawka (`suction_state >= 2`) są wykluczone z nauki. Poniżej 5 mm bliskość platformy wydłuża odpływ żywicy; po rafcie estymata Low-Z ma limit `1,80`. Pierwsza próbka z korpusu miesza się 50/50 z oceną Low-Z.
- **Normalizacja niezależna od geometrii (v2.2, `sgauto_update_viscosity_ex()`):** wagi `60/30/10` (`t_tail` / `r500` / `wait_s`) normalizowane względem hydraulicznej długości drenażu `d_eff = min(chord_mm, sqrt(100 * max_isl_cm2))` przez referencje kwadraturowe `t_ref = sqrt(170² + (0,41 * d_eff²)²)` i `r_ref = sqrt(0,05² + (0,00021 * d_eff²)²)`. Ujednolica to pełne monolity i modele drążone (skok `20 → 12 cm²`: `−0,01 / +0,02` na ECO/Hyperfine; `1,93–2,08×` [Heavy] na `s4u16k_revB` Conjure Sculpt).
- **Ochrony v2.2:** obwiednia `visc_deff_env` wstrzymuje naukę na nagłych progach w dół (`prev_env > 1,35 * d_c`), a bramka małych wysp (`d_eff < 18 mm || max_isl < 5 cm²`) blokuje fałszywy spadek w `Thin`. Kolejne aktualizacje zachowują 82% poprzedniej oceny i 18% nowej. Potwierdzona parzystość `cpl on` ↔ `cpl off` na `s4u12k_revB`.

**Poprawki z audytu już obecne w kodzie** obejmują interpolację przejścia przez połowę siły, oznaczenie braku próbki +500 ms oraz odróżnienie urwanego pomiaru od szybkiego zaniku (kwalifikacja dopiero od 800 ms).

## Jak sprawdzić wpływ temperatury

W [katalogu żywic](resin_catalog.xlsx) w arkuszu **Pomiary** zapisz dwa stabilne odcinki tego samego wydruku pod jednym ID. Oddziel nagrzewanie od pomiarów. Zapisz osobno nastawę i odczyt kuwety. Brak odczytu zostaw pusty. Dobierz warstwy o podobnym polu, największej wyspie i grubości przy Z ≥ 5 mm, bez silnej przyssawki i ze stałym presetem. Porównaj indeks, klasę, flagę 32, obie prędkości S2 i czas oczekiwania. Bez porównywalnej geometrii trudno oddzielić wpływ temperatury od zmiany przekroju.

[Instrukcja katalogu](resin_catalog.md) opisuje źródła i jednostki. Arkusz nie steruje drukarką. Podobne zakresy lepkości Phrozen Aqua Hyperfine i RPG nie oznaczają podobnej mechaniki. Wydłużenie po końcowym utwardzeniu nie określa wytrzymałości świeżej warstwy.

## UV w profilu żywicy

**Bottom UV** i **Normal UV** ograniczają moc w zakresie 30–100%. Puste pole lub 100% pozostawia moc fabryczną. Dla dwóch warstw bazy przy 95%, trzech przejściowych i zwykłych przy 75% kolejne limity wynoszą **95, 95, 90, 85, 80, 75…%**.

Dziewiąte pole profilu przechowuje limit bazy. Starsze wpisy bez tego pola stosują wspólny limit. Aktualizuj razem WebGUI, sgwebd.tcl i libsgtap, bo starszy czytnik pomija dziewięciopolowe wpisy. [Format profilu](exposure_edit.txt) · [Test regresji](../tools/test_resin_uv.py). Osobne limity wymagają jeszcze potwierdzenia na drukarce w tej serii prób.

## Domyślne nastawy `Balanced v2`, sufit siły i `Full Auto` vs `Manual`

- **Świeża instalacja i `Settings → Defaults`:** wszystkie główne przełączniki (`ta_cfg.on`, `dw`, `dl`, `sp`, `tcon`) startują jako `OFF` (100% zachowanie fabryczne). Po włączeniu **Full Auto** od razu aktywny jest preset **`Balanced`** (`400 g/cm²`).
- **Domyślne parametry Manual (Physics v2):** zrównane z bazą `Balanced`, aby włączenie pojedynczego modułu bez ręcznego strojenia nie spowalniało druku poniżej stocka:
  - `tc_def`: 20 warstw bazowych, `rel S1 = 80 °/s`, 2-stopniowe hamowanie powrotu (`{20, 100, 30, 30, 90, 30, 50, 140, 50, 80, 136, 30, 50}`).
  - `man_cfg`: `{ra:1, rr:4, dwr:1, dwa:1, dws:1, rsq:3500, dlsm:1, dlst:400, dln:1, dlaw:1, dlm:10, dlr:8}`.
  - `dl_cfg.limit = 4000 g` (z `dl_smode=1, 400 g/cm²`), `sp_cfg`: `base_layers=20, win_deg=11,0°, min_deg=45°, reb=35%, vis=1`.
  - `wset`: `grad=5,0 g/s, win=0,5 s, min=0,5 s, max=45 s`; `wearly`: `n=20, grad=10,0 g/s, min=0,5 s, max=60 s`.
  - Zapisane pliki użytkowników nie są nadpisywane — na górnym pasku Tilt Control (`#tmanload`) dostępne są przyciski `Load Delicate / Load Balanced / Load Fast`, które od razu odświeżają wszystkie 4 zakładki Manual bez przeładowania strony.
- **Sufit siły (`4000 g` Manual vs `8000 g` Full Auto na S4U / `5000 g` M5U):** w logu `KorokDiorama-figures` (`s4u16k`) największy przekrój korpusu (`12,93 cm²`, 5,2% ekranu) szedł z `lim_eff = 2850 g`, `peak_g = 2760–2945 g` i `rel_v1 = 20,8–24,4 °/s` (sufit nie wchodził do gry), a na rafcie (`71,5 cm²`, `9,5–14,9 kg`) prędkość i tak spadała do minimum `10 °/s`. Full Auto zostawia `8000 g` na S4U (prędkość spada liniowo z siłą), a Manual ma `4000 g` dla bezpieczeństwa przy przełączeniu ze Stress Budget na Fixed Force (przy `400 g/cm²` pokrywa to pełny zakres do ~`10,2 cm²` frontu odrywania).
- **Okno Dynamic Wait i podłogi presetów:** [sgwait.c](../mods/src/sgtap/sgwait.c) wymaga `el >= max(min_eff, win_eff)`, więc `min < win` (np. `0,4 s` przy oknie `0,5 s`) było martwe. Dlatego **Fast** ma `dw_win = 0,5 s`, `dw_min = 0,5 s`, `dw_grad = 4,0 g` (`8,0 g/s`), a **Delicate** `dw_min = 1,0 s` (`40 Hz`; `1,4 s @ 5 Hz`; `2,0 s` raft). Wiersze `Auto hold window` i `Settle hold time` usunięto z GUI (pod spodem zawsze auto `0,5 s @ 40 Hz / 1,0 s @ 5 Hz`, format pliku `WAIT` bez zmian).
- **Bezpieczeństwo `Full Auto (Balanced)` vs `Manual (Balanced)`:** dla ~95% wydruków bezpieczniejszy jest **`Full Auto (Balanced)`** (pętle zamknięte: Second Pull Guard + 4-warstwowe Peel Recovery, żywy Squish Viscosity Index, detekcja `M-peak`/`Plateau`/`Chatter`, FEP stretch lag, duże monolity i strzeżony Snap-off). `Manual (Balanced)` jest bardziej zachowawczy wyłącznie przez niższy twardy sufit siły (`4000 g` vs `8000 g` na S4U).
- **Alerty i ETA w WebGUI:** wyskakujący popup modalny `suction` jest wyłączony (zdarzenia zostają w `peel_log.csv`, Telemetry Studio i tagu Overview). `remainingMs()` w [01_core.js](../mods/src/www/js/01_core.js) liczy ETA jako 30-warstwową średnią uciętą (odrzuca 15% skrajnych warstw) na czystych przejściach `L → L+1` (`0,5 s – 10 min`, ignorując pauzy i uśpienie karty), a do zebrania 3 czystych warstw pokazuje `TotalTicks - CurrentTicks`.

## Baza przypadków z logów (Tilt v2 + ML / symulator)

Zbiorcze obserwacje z realnych wydruków, etykietowane okna warstw (*ground truth*) i kandydaci cech pod przyszły model ML / symulator są zbierane osobno w [tilt_log_cases_PL.md](tilt_log_cases_PL.md).

