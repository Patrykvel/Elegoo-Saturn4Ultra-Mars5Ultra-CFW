# Plan rozwoju funkcji „Pro” dla CFW (Roadmap & Lista zadań)

**Punkt wyjścia:** CFW `V1.35` (Saturn 4 Ultra 16K/12K oraz Mars 5 Ultra, Rev A i Rev B)  
**Drukarki referencyjne:** Concepts 3D Athena II, HeyGears UltraCraft Reflex (RS / Turbo), Formlabs Form Studio 1  
**Wersja angielska:** [`plan_pro_features.md`](plan_pro_features.md)

---

## Kontekst i dostępne zasoby sprzętowe

CFW `V1.35` posiada już zamkniętą pętlę sterowania ruchem: **Dynamic Wait**, **Dynamic Lift** (prędkość tiltu regulowana siłą odrywania) oraz **Dynamic Tilt Move** (adaptacyjny kąt z kompensacją wyporności, *Geometry Gate* i *Snap-off finish*). Wszystkie punkty tego planu działają **w 100% lokalnie** na obecnym sprzęcie drukarki, bez dodatkowych czujników i bez chmury producenta, wykorzystując dane już zbierane przez `libsgtap.so`:

* **Tensometr:** 40 Hz CS1237 (12K / Mars 5 Ultra) oraz 5 Hz UART (16K; upgrade do 40 Hz opisany w [`plan_16k_40hz_PL.md`](plan_16k_40hz_PL.md)).
* **Strumień SPI RLE obrazu warstwy (`sglayer.c`):** dokładne pole naświetlania (`cm²`), obwiednia (`ymin`/`ymax`) i rozkład stref.
* **Sterowanie napędami i optyką:** silniki Z i tilt, UV PWM (`hw_id=0` SoC w Rev A, `hw_id=4` FPGA w Rev B), grzałka kuwety (16K), wentylator UV (25 kHz).
* **Kamera i warstwa Web:** `sgcam` (RTSP → fMP4), `sgwebd.tcl` (API HTTP na `:8080`), modułowy WebGUI (`mods/src/www/`) oraz pamięć eMMC (`/media/mmcblk0p2/sglog/`).

---

## Faza 1 — Wykrywanie awarii i ochrona ekranu *(Priorytet: P0)*
*Inspiracja: Concepts 3D Athena II (detekcja odklejenia z tensometru) oraz HeyGears Reflex (monitoring siły i wykrywanie resztek)*

- [x] **1.1 Wykrywanie odklejenia wydruku (*Print Detachment / Zero-Peel Alert*) (`sgvat.c`, `sgweb.c`, `13_telemetry.js`, WebGUI)** *(Wdrożone — detektor 4 reguł, popup `#detachdlg`, podświetlanie w Telemetry, ręczna pauza i trwały przełącznik `VATGUARD`; auto-pauza i webhooki do zrobienia)*
  - **Zasada działania:** Dla warstw o istotnym polu (np. `cm² >= 2.0–3.0 cm²`), jeśli przez `N` kolejnych warstw (np. `4–6`) siła `peak_g` spada do poziomu samej wyporności (brak wyraźnego piku odrywania / brak `Sep°`), zgłoś **Alert Odklejenia**.
  - **Akcje:** Baner ostrzegawczy w WebGUI, opcjonalne powiadomienie webhookiem (patrz 2.2) oraz opcjonalna **auto-pauza** chroniąca żywicę i LCD.
- [ ] **1.2 Ochrona przed przyssawką i rozwarstwieniem (*Suction / Delamination Anomaly*) (`sgpeel.c`, `sglayer.c`)** *(Częściowo — zakładka Telemetry rysuje wykres `g/cm²` Peel Stress i punkty `1.5×`; automatyczne zwalnianie tiltu po stronie C do zrobienia)*
  - **Zasada działania:** Śledzenie gęstości siły **`peak_g / cm²`**. Nagły skok (np. `> 2×` mediany kroczącej dla zbliżonego pola) oznacza tworzącą się komorę ssącą (*suction cup*) — zapis ostrzeżenia i automatyczne wymuszenie 1–2 wolniejszych, bezpiecznych warstw.
- [x] **1.3 Test resztek w kuwecie przed drukiem (*Vat Debris Check*) (`sgvat.c`, `sgweb.c`, `sgwebd.tcl`, WebGUI)** *(Wdrożone — 3-poziomowy Vat Debris Guard przy starcie druku z medianą z 5 ostatnich wpisów `LEVELS.csv` jako `Z_base` + ręczny test 20 Hz `Run Test` i popup `#vatdlg`)*
  - **Zasada działania:** Przycisk *"Check Vat for Debris"* (oraz opcjonalny krok przed drukiem): powolny zjazd w pobliże `Z = 0` z wysoką czułością tensometru i porównanie profilu oporu z zapisaną bazą pustej kuwety, aby wykryć utwardzone kawałki żywicy zanim uszkodzą ekran.

---

## Faza 2 — Smart ETA, historia wydruków i powiadomienia *(Priorytet: P0–P1)*
*Inspiracja: Formlabs Form Studio 1 (PreForm / Dashboard / Form Mobile) oraz HeyGears Blueprint GO*

- [ ] **2.1 Smart ETA i licznik zaoszczędzonego czasu (`sglog.c`, `sgweb.c`, `mods/src/www/`)**
  - **Zasada działania:** Stockowe ETA z `chitu` zakłada stały czas warstwy i mocno się rozjeżdża przy Dynamic Wait + Dynamic Tilt. Wyliczanie realnego ETA z okna ostatnich `N` warstw, wyświetlanie realnej godziny końca (np. `Ends 23:42`) oraz **sumarycznego czasu zaoszczędzonego względem stocka**.
- [ ] **2.2 Lokalne powiadomienia i webhooki (`sgwebd.tcl`, WebGUI zakładka System)**
  - **Zasada działania:** Opcjonalny klient HTTP webhook wspierający **ntfy**, **Telegram**, **Discord** oraz ogólny JSON POST (np. lokalny **Home Assistant**) — w 100% konfigurowany przez użytkownika, zero chmury producenta.
  - **Zdarzenia:** Start druku, koniec druku, pauza, Alert Odklejenia, alert anomalii/niskiej żywicy, opcjonalny kamień milowy (np. 50%) + snapshot z kamery `sgcam`.
- [ ] **2.3 Historia wydruków i raporty po druku (*Print History & Post-Mortem*) (`sglog.c`, `sgwebd.tcl`, WebGUI)** *(Częściowo — karta Print job history pokazuje listę logów CSV/timelapse i otwiera Telemetry Inspector; brak `history.jsonl`, estymacji zużycia żywicy `ml` i kart z zaoszczędzonym czasem)*
  - **Zasada działania:** Zapis lekkiego podsumowania JSON po każdym wydruku w `/media/mmcblk0p2/sglog/history.jsonl` (nazwa pliku, czas rzeczywisty, zaoszczędzony czas, szacowane zużycie żywicy `∑ cm² × h` w `ml`, max `peak_g`, średni `Sep°`, status `OK / Aborted / Alert`, link do `peel_log.csv`).
  - **UI:** Tabela/modal historii w WebGUI do porównywania wydruków i przeglądania trendów `Per Layer`.
- [ ] **2.4 Wsparcie PWA (*Progressive Web App*) (`mods/src/www/`)**
  - **Zasada działania:** Dodanie `manifest.json`, ikon aplikacji i dopasowań mobilnych, aby WebGUI można było przypiąć na ekran telefonu (iOS/Android) jak natywną aplikację po LAN/VPN.

---

## Faza 3 — Lepkość żywicy, kondycja FEP-a i materiały eksploatacyjne *(Priorytet: P1)*
*Inspiracja: Concepts 3D Athena II (analiza fazy squish i lepkości) oraz Formlabs Dashboard (liczniki eksploatacji)*

- [ ] **3.1 Wskaźnik lepkości żywicy na żywo (*Resin Viscosity / Squish Index*) (`sgwait.c`, `sgweb.c`, WebGUI)**
  - **Zasada działania:** Pomiar stałej czasowej opadania siły ściskania w fazie Dynamic Wait (np. czas spadku z 80% do 20% szczytowej siły ściskania, znormalizowany przez `cm²`).
  - **UX:** Wskaźnik typu `Thin / Normal / Thick–Cold` — szczególnie przydatny na 12K / Mars 5 Ultra bez grzałki; na 16K może sugerować podniesienie temperatury grzałki.
- [ ] **3.2 Inteligentny licznik zużycia FEP (*Smart FEP Health*) (`sgpeel.c`, `sglog.c`, `sgwebd.tcl`, WebGUI)**
  - **Zasada działania:** Zamiast ślepego licznika warstw — zliczanie **skumulowanego pola naświetlenia (`m²`)** oraz śledzenie długoterminowego trendu **`Sep°` (kąta oderwania)** i **`peak_g / cm²`** dla warstw średniej wielkości. Rozciągający się FEP powoduje systematyczny wzrost `Sep°`.
  - **UI:** Karta/wskaźnik *FEP / Vat Health* z przyciskiem *"Reset after FEP change"*.
- [ ] **3.3 Licznik materiałów eksploatacyjnych (*Consumables Tracker*) (`sglog.c`, `sgwebd.tcl`, WebGUI)**
  - **Zasada działania:** Zapis realnego czasu świecenia **UV LED / LCD (w godzinach)**, przebiegu osi Z (`m`), liczby cykli tiltu oraz prostego estymatora pozostałej żywicy w kuwecie (`ml` na podstawie `∑ cm² × h`).

---

## Faza 4 — Kinematyka zależna od geometrii i profile optyczne *(Priorytet: P1–P2)*
*Inspiracja: HeyGears Dynamic Motion Algorithm 3.0 oraz Concepts 3D Athena II Smart Kinematics*

- [x] **4.1 Auto-Slow na skoku pola `Δcm²` (*Auto Transition Layers*) (`sglayer.c`, `sgdl.c`, `sgtilt.c`, `sgpeel.c`)** *(Wdrożone)*
  - **Zasada działania:** Wykrywanie gwałtownego skoku pola między warstwami (przejście z podpór w płaską podstawę modelu) i chirurgiczne zwolnienie wyłącznie startu odrywania (`start_ds`) + ochrona *Geometry Gate* na maks. 3 warstwy z automatycznym *early-exit* z tensometru (`< 55%` limitu), bez ręcznego wpisywania zakresów w *Slow Layers*.
- [x] **4.2 Rozróżnianie „dużo drobnych wysp” vs „monolit” w `sglayer.c` (`sglayer.c`, `sgdl.c`, `sgpeel.c`, `sgwait.c`)** *(Wdrożone)*
  - **Zasada działania:** Odróżnienie `20 cm²` złożonego z 200 cienkich końcówek podpór od jednego litego krążka `20 cm²` na podstawie ważonej polem szerokości cięciwy (`w_chord_mm`) i współczynnika `mono` (`0..1`) liczonych w natywnej rozdzielczości LCD podczas dekodowania RLE (oraz ostrzejszy podgląd `640×360`). Podpięte pod *Dynamic Lift* (`eff_cm2`), *Dynamic Tilt* (`sp_geom_angle` + `0.75×` `vfast_gate` dla podpór), *Dynamic Wait* (skracanie `min_wait` na podporach), `peel_log.csv` i pigułkę `Area` w WebGUI.
- [x] **4.3 Moc UV (`%` PWM) w *Resin Profiles* (`sgexpo.c`, `sgwebd.tcl`, WebGUI)** *(Wdrożone)*
  - **Zasada działania:** Dodanie kolumny `UV (%)` (`30–100%`) w tabeli *Resin Profiles* (działa na Rev A SoC PWM0 i Rev B FPGA PWM0 przez bezpieczne obniżanie `SG_DSP_PWM`) — np. `70–80%` dla żywic przezroczystych/detalicznych przeciwko *light-bleed*, `100%` dla szybkich i mocno pigmentowanych.

---

## Faza 5 — Wbudowane studio kalibracji i „Quality of Life” *(Priorytet: P2)*
*Inspiracja: Concepts 3D Athena II (kalibracja 1-click) oraz Formlabs Form Studio 1*

- [x] **5.1 Generator kalibracji ekspozycji bez slicera (`12_calibration.js`, `sgmx.c`, `sgefc.c`)** *(Wdrożone — przeglądarkowy slicer STL i generator `.goo` 1/2/3/4/6/8 stref + kostek kalibracyjnych EFC 6 stref, samouzbrajające się nagłówki `CFWMX`/`CFWEFC` przy ponownym druku oraz przycisk 1-click Generate, Upload & Print)*
  - **Zasada działania:** W WebGUI wybierasz żywicę, wysokość warstwy i zakres czasów (np. `1.4–2.9 s`); przeglądarka generuje gotowy, lekki plik `.goo` z tablicą testową (4 lub 6 numerowanych kafelków), wysyła go na drukarkę i automatycznie ustawia strefy `sgmx` jednym kliknięciem.
- [ ] **5.2 Smart Vat Clean z poziomu WebGUI (`sgdisp.c`, `sgheat.c`, `sgwebd.tcl`, WebGUI)** *(Częściowo — wdrożono Spot Vat Clean `lcdclean` z wyborem stref i czasem 5–30 s @ 100% UV; brak automatycznego zjazdu Z „zatop stary support”)*
  - **Zasada działania:** Regulowany czas naświetlania (`10–30 s`) oraz opcjonalny tryb **„zatop stary support”** (zjazd stołu na bezpieczną wysokość przed naświetleniem, aby stary support wtopił się w błonę jako uchwyt do łatwego zerwania bez skrobania FEP-a).
- [x] **5.3 Auto-Timelapse zsynchronizowany z warstwą (`sgcam.c`, `sgwait.c`, `09_files_hist.js`, WebGUI)** *(Wdrożone — przełącznik `tlsw`, zapis 1 klatki H.264 na warstwę powyżej `Z = 40 mm` z limitem 2 GB i pobieraniem z Print job history; podgląd w przeglądarce do zrobienia)*
  - **Zasada działania:** Zapis 1 klatki JPEG na warstwę (lub co `K` warstw) zaraz po zakończeniu tiltu, gdy stół jest odsłonięty, z twardym limitem miejsca na eMMC oraz podglądem/pobieraniem z WebGUI.
- [ ] **5.4 Sekwencja ociekania po druku (*Post-Print Warm Drain / Drip Routine*) (`sgheat.c`, `sgwebd.tcl`, WebGUI)**
  - **Zasada działania:** Opcjonalne zatrzymanie stołu tuż nad kuwetą po zakończeniu druku (a na 16K podtrzymanie ciepłej kuwety przez `10–15 min`), aby rzadsza żywica dokładnie spłynęła z modelu przed myciem.
- [ ] **5.5 Szybki *Pre-Flight Check* plików `.goo` / `.ctb` w WebGUI (`mods/src/www/`)**
  - **Zasada działania:** Analiza nagłówka pliku przed startem druku: ostrzeżenie o niezgodnej wysokości warstwy z aktywnym *Resin Profile*, podgląd szacowanego zużycia żywicy (`ml`) oraz statusu kluczowych zabezpieczeń.

---

## Rekomendowana kolejność realizacji (Top 3 na start)

1. **Etap A — Bezpieczeństwo i powiadomienia:** ~~`1.1` Wykrywanie odklejenia (*Zero-Peel Alert*)~~ *(gotowe)* + `2.2` Lokalne webhooki (ntfy / Telegram / Discord / Home Assistant).
2. **Etap B — Telemetria i widoczny zysk z CFW:** `2.1` Smart ETA + licznik zaoszczędzonego czasu + `2.3` Historia wydruków + `2.4` PWA.
3. **Etap C — Fizyka druku klasy „Pro”:** ~~`4.1` Auto-Slow na skoku `Δcm²`~~ *(gotowe)* + `3.1` Wskaźnik lepkości (*Squish Index*) + `3.2` Smart FEP Health z trendu `Sep°`.
