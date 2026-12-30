# Tilt Physics v2 · Ustalenia do kolejnych sesji

Sprawdzono w kodzie `85423d7`. [Plan PL](plans/plan_tilt_physics_v2_PL.md) i [mapa algorytmu](tilt_algorithm_v2_PL.pdf) opisują wcześniejszy etap. Przy zmianach nastaw sprawdź przede wszystkim [sgauto.h](../mods/src/sgtap/sgauto.h).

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

- `visc_idx` jest bezwymiarowym wskaźnikiem z przebiegu siły po powrocie kuwety. Nie ma ustalonego przelicznika na mPa·s z karty technicznej.
- Raft i silna przyssawka (`suction_state >= 2`) są wykluczone z nauki. Poniżej 5 mm bliskość platformy wydłuża odpływ żywicy. Po rafcie w tej strefie estymata ma limit 1,80. Pierwsza próbka z korpusu miesza się z wcześniejszą oceną po połowie.
- Dla korpusu główna ścieżka łączy znormalizowane wartości czasu zaniku siły o połowę od +300 ms (50%), udziału siły pozostałej w próbkach +500…700 ms (25%) i czasu oczekiwania (25%). Duża siła utrzymująca się na jednostkę powierzchni może podnieść wynik. Kolejne aktualizacje zachowują 82% poprzedniej oceny i 18% nowej.

**Poprawki z audytu już obecne w kodzie** obejmują interpolację przejścia przez połowę siły, oznaczenie braku próbki +500 ms oraz odróżnienie urwanego pomiaru od szybkiego zaniku. Jeśli siła nie spadła do połowy, obserwowany czas jest dolną granicą. Do nauki taki wynik kwalifikuje się dopiero od 800 ms. Wagi 60/30/10 pozostają hipotezą do porównania na tych samych logach.

## Jak sprawdzić wpływ temperatury

W [katalogu żywic](resin_catalog.xlsx) w arkuszu **Pomiary** zapisz dwa stabilne odcinki tego samego wydruku pod jednym ID. Oddziel nagrzewanie od pomiarów. Zapisz osobno nastawę i odczyt kuwety. Brak odczytu zostaw pusty. Dobierz warstwy o podobnym polu, największej wyspie i grubości przy Z ≥ 5 mm, bez silnej przyssawki i ze stałym presetem. Porównaj indeks, klasę, flagę 32, obie prędkości S2 i czas oczekiwania. Bez porównywalnej geometrii trudno oddzielić wpływ temperatury od zmiany przekroju.

[Instrukcja katalogu](resin_catalog.md) opisuje źródła i jednostki. Arkusz nie steruje drukarką. Podobne zakresy lepkości Phrozen Aqua Hyperfine i RPG nie oznaczają podobnej mechaniki. Wydłużenie po końcowym utwardzeniu nie określa wytrzymałości świeżej warstwy.

## UV w profilu żywicy

**Bottom UV** i **Normal UV** ograniczają moc w zakresie 30–100%. Puste pole lub 100% pozostawia moc fabryczną. Dla dwóch warstw bazy przy 95%, trzech przejściowych i zwykłych przy 75% kolejne limity wynoszą **95, 95, 90, 85, 80, 75…%**.

Dziewiąte pole profilu przechowuje limit bazy. Starsze wpisy bez tego pola stosują wspólny limit. Aktualizuj razem WebGUI, sgwebd.tcl i libsgtap, bo starszy czytnik pomija dziewięciopolowe wpisy. [Format profilu](exposure_edit.txt) · [Test regresji](../tools/test_resin_uv.py). Osobne limity wymagają jeszcze potwierdzenia na drukarce w tej serii prób.

## Baza przypadków z logów (Tilt v2 + ML / symulator)

Zbiorcze obserwacje z realnych wydruków, etykietowane okna warstw (*ground truth*) i kandydaci cech pod przyszły model ML / symulator są zbierane osobno w [tilt_log_cases_PL.md](tilt_log_cases_PL.md).
