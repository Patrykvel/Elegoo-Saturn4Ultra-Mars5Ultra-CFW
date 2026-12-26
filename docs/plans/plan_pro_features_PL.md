# Plan rozwoju funkcji „Pro” dla CFW (Roadmap & Lista zadań)

**Punkt wyjścia:** CFW `V1.5.3` (Saturn 4 Ultra 16K/12K oraz Mars 5 Ultra, Rev A i Rev B)  
**Drukarki referencyjne:** Concepts 3D Athena II, HeyGears UltraCraft Reflex (RS / Turbo), Formlabs Form Studio 1, Open Resin Alliance (LUMEN)  
**Wersja angielska:** [`plan_pro_features.md`](plan_pro_features.md)

---

## Kontekst i dostępne zasoby sprzętowe

CFW `V1.5.3` posiada już zamkniętą pętlę sterowania ruchem: **Dynamic Wait**, **Dynamic Lift** + **Auto-Slow**, **Dynamic Tilt Move** (z kompensacją wyporności, *Geometry Gate* i *Snap-off*), **Z Single Rise**, silnik RLE w locie dla **Elephant Foot Compensation (EFC)** i **XY Shrinkage**, **7-krokowy kreator poziomowania stołu**, **Telemetry Studio** (z eksportem 4K PNG) oraz WebGUI w stylu frosted-glass (Desktop i Mobile). Wszystkie punkty tego planu działają **w 100% lokalnie** na obecnym sprzęcie drukarki, bez dodatkowych czujników i bez chmury producenta, wykorzystując dane już zbierane przez `libsgtap.so`:

* **Tensometr:** 40 Hz CS1237 (12K / Mars 5 Ultra) oraz 5 Hz / bezpieczny IRQ **40 Hz** przełączany na żywo po UART (`gauge_mode.sh`, 16K).
* **Strumień SPI RLE obrazu warstwy (`sglayer.c`, `sgefc.c`, `sgmx.c`):** dokładne pole naświetlania (`cm²`), natywna szerokość cięciwy (`w_chord_mm`), współczynnik monolitu (`mono`), obwiednia (`ymin`/`ymax`), podgląd na żywo `640×360` oraz modyfikacja RLE w czasie rzeczywistym.
* **Sterowanie napędami i optyką:** silniki Z i tilt, UV PWM (`hw_id=0` SoC w Rev A, `hw_id=4` FPGA w Rev B), grzałka kuwety (16K), wentylator UV (25 kHz).
* **Kamera i warstwa Web:** `sgcam` (RTSP → fMP4 + timelapse H.264 zsynchronizowany z warstwami), `sgwebd.tcl` (API HTTP na `:8080`), modułowy WebGUI (`mods/src/www/`) oraz pamięć eMMC (`/media/mmcblk0p2/sglog/`).

---

## Faza 1 — Wykrywanie awarii i ochrona ekranu *(Priorytet: P0)*
*Inspiracja: Concepts 3D Athena II (detekcja odklejenia z tensometru) oraz HeyGears Reflex (monitoring siły i wykrywanie resztek)*

- [x] **1.1 Wykrywanie odklejenia wydruku (*Print Detachment / Zero-Peel Alert*) (`sgvat.c`, `sgweb.c`, `13_telemetry.js`, WebGUI)** *(Wdrożone — detektor 4 reguł, popup `#detachdlg`, podświetlanie w Telemetry, ręczna pauza i trwały przełącznik `VATGUARD`; opcjonalna auto-pauza i webhooki do zrobienia)*
  - **Zasada działania:** Dla warstw o istotnym polu (np. `cm² >= 2.0–3.0 cm²`), jeśli przez `N` kolejnych warstw (np. `4–6`) siła `peak_g` spada do poziomu samej wyporności (brak wyraźnego piku odrywania / brak `Sep°`), zgłoś **Alert Odklejenia**.
  - **Akcje:** Baner ostrzegawczy w WebGUI, opcjonalne powiadomienie webhookiem (patrz 2.2) oraz opcjonalna **auto-pauza** chroniąca żywicę i LCD.
- [ ] **1.2 Ochrona przed przyssawką i rozwarstwieniem (*Suction / Delamination Anomaly*) (`sgpeel.c`, `sglayer.c`)** *(Częściowo — Telemetry Studio rysuje wykres `g/cm²` Peel Stress i pigułki anomalii `1.5×`; automatyczne zwalnianie tiltu po stronie C do zrobienia)*
  - **Zasada działania:** Śledzenie gęstości siły **`peak_g / cm²`**. Nagły skok (np. `> 2×` mediany kroczącej dla zbliżonego pola) oznacza tworzącą się komorę ssącą (*suction cup*) — zapis ostrzeżenia i automatyczne wymuszenie 1–2 wolniejszych, bezpiecznych warstw.
- [x] **1.3 Test resztek w kuwecie przed drukiem (*Vat Debris Check*) (`sgvat.c`, `sgweb.c`, `sgwebd.tcl`, WebGUI)** *(Wdrożone — 3-poziomowy Vat Debris Guard przy starcie druku z medianą z 5 ostatnich wpisów `LEVELS.csv` jako `Z_base` + ręczny test 20 Hz `Run Test` i popup `#vatdlg`)*
  - **Zasada działania:** Przycisk *"Check Vat for Debris"* oraz krok przed drukiem: powolny zjazd w pobliże `Z = 0` z wysoką czułością tensometru i porównanie profilu oporu z bazą, aby wykryć utwardzone kawałki żywicy zanim uszkodzą ekran.

---

## Faza 2 — Smart ETA, historia wydruków i powiadomienia *(Priorytet: P0–P1)*
*Inspiracja: Formlabs Form Studio 1 (PreForm / Dashboard / Form Mobile) oraz HeyGears Blueprint GO*

- [ ] **2.1 Smart ETA i licznik zaoszczędzonego czasu (`sglog.c`, `sgweb.c`, `mods/src/www/`)**
  - **Zasada działania:** Stockowe ETA z `chitu` zakłada stały czas warstwy i mocno się rozjeżdża przy Dynamic Wait + Dynamic Tilt + Z Single Rise. Wyliczanie realnego ETA z okna ostatnich `N` warstw, wyświetlanie realnej godziny końca (np. `Ends 23:42`) oraz **sumarycznego czasu zaoszczędzonego względem stocka**.
- [ ] **2.2 Lokalne powiadomienia i webhooki (`sgwebd.tcl`, WebGUI zakładka System)**
  - **Zasada działania:** Opcjonalny klient HTTP webhook wspierający **ntfy**, **Telegram**, **Discord** oraz ogólny JSON POST (np. lokalny **Home Assistant**) — w 100% konfigurowany przez użytkownika, zero chmury producenta.
  - **Zdarzenia:** Start druku, koniec druku, pauza, Alert Odklejenia, alert anomalii/przyssawki, opcjonalny kamień milowy (np. 50%) + snapshot z kamery `sgcam`.
- [ ] **2.3 Historia wydruków i raporty po druku (*Print History & Post-Mortem*) (`sglog.c`, `sgwebd.tcl`, WebGUI)** *(Częściowo — karta Print job history pokazuje listę logów CSV/timelapse i otwiera Telemetry Studio z eksportem 4K PNG; brak `history.jsonl`, estymacji zużycia żywicy `ml` i kart z zaoszczędzonym czasem)*
  - **Zasada działania:** Zapis lekkiego podsumowania JSON po każdym wydruku w `/media/mmcblk0p2/sglog/history.jsonl` (nazwa pliku, czas rzeczywisty, zaoszczędzony czas, szacowane zużycie żywicy `∑ cm² × h` w `ml`, max `peak_g`, średni `Sep°`, status `OK / Aborted / Alert`, link do `peel_log.csv`).
  - **UI:** Tabela/modal historii w WebGUI do porównywania wydruków i przeglądania trendów `Per Layer`.
- [ ] **2.4 Wsparcie PWA (*Progressive Web App*) (`mods/src/www/`)** *(Częściowo — w `V1.5.3` wdrożono Mobile Cockpit, dedykowaną zakładkę Camera i 1-ekranowe widoki mobilne; do dodania `manifest.json` i ikony aplikacji na ekran główny)*
  - **Zasada działania:** Dodanie `manifest.json`, ikon aplikacji i metatagów trybu standalone, aby WebGUI można było przypiąć na ekran telefonu (iOS/Android) jak natywną aplikację po LAN/VPN.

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

## Faza 4 — Kinematyka zależna od geometrii, optyka i kalibracja *(Priorytet: P1–P2)*
*Inspiracja: HeyGears Dynamic Motion Algorithm 3.0 oraz Concepts 3D Athena II Smart Kinematics*

- [x] **4.1 Auto-Slow na skoku pola `Δcm²` (*Auto Transition Layers*) (`sglayer.c`, `sgdl.c`, `sgtilt.c`, `sgpeel.c`)** *(Wdrożone)*
  - **Zasada działania:** Wykrywanie gwałtownego skoku pola między warstwami (przejście z podpór w płaską podstawę modelu) i chirurgiczne zwolnienie wyłącznie startu odrywania (`start_ds`) + ochrona *Geometry Gate* na maks. 3 warstwy z automatycznym *early-exit* z tensometru (`< 55%` limitu), bez ręcznego wpisywania zakresów w *Slow Layers*.
- [x] **4.2 Rozróżnianie „dużo drobnych wysp” vs „monolit” w `sglayer.c` (`sglayer.c`, `sgdl.c`, `sgpeel.c`, `sgwait.c`)** *(Wdrożone)*
  - **Zasada działania:** Odróżnienie `20 cm²` złożonego z 200 cienkich końcówek podpór od jednego litego krążka `20 cm²` na podstawie ważonej polem szerokości cięciwy (`w_chord_mm`) i współczynnika `mono` (`0..1`) liczonych w natywnej rozdzielczości LCD podczas dekodowania RLE (oraz ostrzejszy podgląd `640×360`). Podpięte pod *Dynamic Lift* (`eff_cm2`), *Dynamic Tilt* (`sp_geom_angle` + `0.75×` `vfast_gate` dla podpór), *Dynamic Wait* (skracanie `min_wait` na podporach), `peel_log.csv` i pigułkę `Area` w WebGUI.
- [x] **4.3 Moc UV (`%` PWM) w *Resin Profiles* (`sgexpo.c`, `sgwebd.tcl`, WebGUI)** *(Wdrożone)*
  - **Zasada działania:** Dodanie kolumny `UV (%)` (`30–100%`) w tabeli *Resin Profiles* (działa na Rev A SoC PWM0 i Rev B FPGA PWM0 przez bezpieczne obniżanie `SG_DSP_PWM`) — np. `70–80%` dla żywic przezroczystych/detalicznych przeciwko *light-bleed*, `100%` dla szybkich i mocno pigmentowanych.
- [x] **4.4 Silnik RLE w locie: Elephant Foot Compensation (EFC) i korekcja skurczu XY (`sgefc.c`, `sgefcalg.h`, `sgxyalg.h`, WebGUI)** *(Wdrożone)*
  - **Zasada działania:** Prawdziwe 2-etapowe EFC Core+Edge, Erozja, Edge Dimming, 6-strefowa kalibracja EFC oraz niezależne skalowanie X/Y (`95–105%`) per żywica bezpośrednio w strumieniu SPI RLE — bez ponownego cięcia w slicerze.
- [x] **4.5 Z Single Rise i 7-krokowy kreator poziomowania stołu (`sgzmon.c`, `sglevel.c`, `14_leveling.js`)** *(Wdrożone)*
  - **Zasada działania:** Zastąpienie wolnego dwuetapowego ruchu Z (`0.05 mm/s`) jednym płynnym podnoszeniem w trakcie powrotu kadzi (`0.05–5.0 mm/s`) oraz niskosiłowy pomiar 4 narożników ze wskazówkami obrotu śrub w notacji zegarowej Klipper `HH:MM`.

---

## Faza 5 — Wbudowane studio kalibracji i „Quality of Life” *(Priorytet: P2)*
*Inspiracja: Concepts 3D Athena II (kalibracja 1-click) oraz Formlabs Form Studio 1*

- [x] **5.1 Generator kalibracji ekspozycji bez slicera (`12_calibration.js`, `sgmx.c`, `sgefc.c`)** *(Wdrożone — przeglądarkowy slicer STL i generator `.goo` 1/2/3/4/6/8 stref z wypukłymi etykietami 3D + kostek kalibracyjnych EFC 6 stref, samouzbrajające się nagłówki `CFWMX`/`CFWEFC` przy ponownym druku oraz przycisk 1-click Generate, Upload & Print)*
  - **Zasada działania:** W WebGUI wybierasz żywicę, wysokość warstwy i zakres czasów; przeglądarka generuje gotowy, lekki plik `.goo` w natywnej rozdzielczości, wysyła go na drukarkę i automatycznie ustawia strefy `sgmx` jednym kliknięciem.
- [ ] **5.2 Smart Vat Clean z poziomu WebGUI (`sgdisp.c`, `sgheat.c`, `sgwebd.tcl`, WebGUI)** *(Częściowo — wdrożono Spot Vat Clean `lcdclean` z wyborem stref i czasem 5–30 s @ 100% UV; brak automatycznego zjazdu Z „zatop stary support”)*
  - **Zasada działania:** Regulowany czas naświetlania (`10–30 s`) oraz opcjonalny tryb **„zatop stary support”** (zjazd stołu na bezpieczną wysokość przed naświetleniem, aby stary support wtopił się w błonę jako uchwyt do łatwego zerwania bez skrobania FEP-a).
- [x] **5.3 Auto-Timelapse zsynchronizowany z warstwą (`sgcam.c`, `sgwait.c`, `09_files_hist.js`, WebGUI)** *(Wdrożone — przełącznik `tlsw`, zapis 1 klatki H.264 na warstwę powyżej `Z = 40 mm` z limitem 2 GB i pobieraniem z Print job history; podgląd w przeglądarce do zrobienia)*
  - **Zasada działania:** Zapis 1 klatki na warstwę zaraz po zakończeniu tiltu, gdy stół jest odsłonięty, z twardym limitem miejsca na eMMC oraz pobieraniem z WebGUI.
- [ ] **5.4 Sekwencja ociekania po druku (*Post-Print Warm Drain / Drip Routine*) (`sgheat.c`, `sgwebd.tcl`, WebGUI)**
  - **Zasada działania:** Opcjonalne zatrzymanie stołu tuż nad kuwetą po zakończeniu druku (a na 16K podtrzymanie ciepłej kuwety przez `10–15 min`), aby rzadsza żywica dokładnie spłynęła z modelu przed myciem.
- [ ] **5.5 Szybki *Pre-Flight Check* plików `.goo` / `.ctb` / `.lumen` w WebGUI (`mods/src/www/`)**
  - **Zasada działania:** Analiza nagłówka pliku przed startem druku: ostrzeżenie o niezgodnej wysokości warstwy lub rozdzielczości LCD z aktywnym *Resin Profile*, podgląd szacowanego zużycia żywicy (`ml`) oraz statusu kluczowych zabezpieczeń.

---

## Faza 6 — Otwarte formaty druku i ekosystem *(Priorytet: P2)*
*Inspiracja: Open Resin Alliance (`LUMEN v1.0`, slicer DragonFruit)*

- [ ] **6.1 Obsługa formatu LUMEN (`v1.0`) (`sglumen`, `sglumen_rt.c`, `sgspi.c`, `sgcam.c`, `sgwebd.tcl`, WebGUI)** — *Szczegółowy plan implementacji (EN): [`plan_lumen_format.md`](plan_lumen_format.md)*
  - **Zasada działania:** Podejście hybrydowe `CFWLUM` proxy `.lumen.goo` + osobny streamingowy dekoder `sglumen` (`zstddeclib.c`, konwersja run-po-runie REE → FPGA half-row RLE, pre-decode warstwy `N+1` w tle) + wtrysk w strumieniu SPI przed `sglayer.c` / `sgmx.c` / `sgefc.c`.
  - **Możliwości:** Wielokrotnie mniejsze pliki (`zstd` + słownik `ZDIC`) po Wi-Fi i na eMMC, automatyczne wykrywanie `.lumen` po USB bez przeglądarki, pełna obsługa nadpisań `LROV`, ostre podglądy PNG `PREV`, walidacja `CRC-32C` / `LHAS` oraz import profilu `PROF` 1 kliknięciem do *Resin Profiles*.

---

## Rekomendowana kolejność kolejnych etapów

1. **Etap A — Bezpieczeństwo i powiadomienia:** `2.2` Lokalne webhooki (ntfy / Telegram / Discord / Home Assistant) + opcjonalna auto-pauza w `1.1` + `1.2` automatyczna ochrona przed przyssawką po stronie C.
2. **Etap B — Telemetria i wygoda mobilna:** `2.1` Smart ETA + licznik zaoszczędzonego czasu + `2.3` `history.jsonl` i estymacja żywicy `ml` + `2.4` `manifest.json` i ikony PWA.
3. **Etap C — Fizyka druku i eksploatacja:** `3.1` Wskaźnik lepkości (*Squish Index*) + `3.2` Smart FEP Health (trend `Sep°`) + `3.3` licznik godzin UV/LCD i materiałów.
4. **Etap D — Otwarte formaty nowej generacji:** `6.1` Obsługa formatu LUMEN `v1.0` ([`plan_lumen_format.md`](plan_lumen_format.md)) + `5.5` *Pre-Flight Check* plików.
