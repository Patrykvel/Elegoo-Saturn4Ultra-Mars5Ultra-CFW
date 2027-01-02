# Plan projektu i Roadmapa CFW (`saturn-4-Ultra-12K-16K-CFW`)

Główny dokument architektury, ukończonych funkcji oraz zaplanowanej roadmapy custom firmware (CFW) dla **Elegoo Saturn 4 Ultra (12K / 16K)** i **Mars 5 Ultra (9K)** (Rev A / Rev B = **6 targetów**).  
Bieżący postęp sesji i najbliższe kroki są śledzone wyłącznie w [`STATUS.md`](../../STATUS.md).  
Szczegółowe plany techniczne dużych modułów w [`docs/plans/`](.):
- **[`plan_full_auto_tilt.md`](plan_full_auto_tilt.md)** — tryb *Full Auto Tilt Control* (historyczny plan v1, wdrożony: dynamiczny limit `g/cm²` × aktywny pas frontu Y, waveform `F(θ)`, 18 kodów decyzji)
- **[`plan_tilt_physics_v2.md`](plan_tilt_physics_v2.md) / [`PL`](plan_tilt_physics_v2_PL.md)** — Full Auto Tilt Physics v2.0, wdrożone sterowanie i [przewodnik wizualny](../tilt_physics_v2_PL.pdf)
- **Tilt Physics v2.1** ([PL](plan_tilt_physics_v2.1_PL.md) / [EN](plan_tilt_physics_v2.1.md)) — zakończone etapy 0–4. [Zasady zmian i walidacji](../tilt_physics_notes_PL.md) oraz [przypadki testowe](../tilt_log_cases_PL.md).
- **Tilt Physics v2.2** ([PL](plan_tilt_physics_v2.2_PL.md) / [EN](plan_tilt_physics_v2.2.md)) — zakończone etapy 0–4 (normalizacja lepkości niezależna od geometrii, `RAMPMODE=1` na 16K, `visc_idx` w `peel_log.csv`, parzystość `cpl on/off`).
- **Tilt Physics v2.3 & Closed-Loop v2** ([PL](plan_tilt_physics_v2.3_PL.md) / [EN](plan_tilt_physics_v2.3.md)) — plan kolejnej iteracji (średnica hydrauliczna 2D $d_{\text{hyd}} = 4A/P$, predykcyjny Lookahead, Z-Control v2 o zerowym narzucie, Partial Detachment, pamięć lepkości $\eta(T)$ w Resin Profile, adaptacyjny `wait_after_cure`).
- **[`plan_anti_warp.md`](plan_anti_warp.md)** — silnik *Anti-Warp* (wdrożony: 2/3-pass partial exposure w strumieniu SPI RLE + Calibration Zone)
- **[`plan_lumen_format.md`](plan_lumen_format.md)** — obsługa otwartego formatu druku *LUMEN (`v1.0`)* (wdrożony: `sglumen` + `sglumen_rt.c` + `MULTI_SECTOR`)
- **[`plan_custom_print_loop_PL.md`](plan_custom_print_loop_PL.md)** — szkic architektoniczny: lookahead `.goo`/`.ctb`, kontrola osi Z (*Z-Squish* + hybrydowy *Z-Lift*) i *Custom Print Loop* na HAL-u `chitu` (bez hakowania `T_PROFPTR` / `W_EXPO`)

**Punkt wyjścia:** `RELEASE V1.5.7` (`main`, zweryfikowane `1,534/1,534` słów sygnatur na 6/6 targetach)<br>
**Specyfikacja sprzętu i macierz możliwości (`SG_*`):** [`docs/printers/README.md`](../printers/README.md) · **Architektura:** [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md)

---

## 1. Niezmienniki bezpieczeństwa i platformy

* **Wyłącznie wolumen `customer` (UBIFS):** nigdy nie modyfikujemy CIS, IPL, IPL_CUST, U-Boota, układu partycji, środowiska U-Boota, kernela ani `rootfs`. Jedyne `fw_setenv` w projekcie to `EMMCUpgradeEnable` w `mods/customer/mod/stock_restore.sh`.
* **Zakaz cross-flashu:** obrazy budowane przez `tools/targets.py` → `tools/build_mod.sh` ściśle weryfikują 5 pól tożsamości (`chitu` SHA-256, MD5 i rozmiar obrazu stockowego, `cbd_board_name`, `#upgrade_bin_version`).
* **Natywne C (`mods/src/sgtap/`):** cross-kompilacja `arm-linux-gnueabihf-gcc` pod glibc **2.28** (32-bit `time_t`/`off_t`, zero ostrzeżeń, `fork`/`vfork`-safe, zakaz `strtol`/`strtoull`/`atoi`/`sscanf`/`scanf`).
* **Bezpieczeństwo w czasie działania:** każdy moduł patchy pamięci sprawdza tablicę słów `*_sig[]` (wyłącza się przy niezgodności), respektuje kill-switche `/customer/mod/<moduł>_disable`, a pełne załadowanie nowego `libsgtap.so` wymaga fizycznego power-cycle.
* **100% lokalnie (LAN):** zero wymuszonej chmury i zero przymusowych OTA; pełny podgląd sprzętu bez dodatkowych czujników.

---

## 2. Obsługiwane drukarki i targety (6/6 — Gotowe)

| Target | Drukarka i rewizja | Stock FW | Board ID | LCD | Z Max | Grzałka | UV PWM | Tensometr |
|---|---|---|---|---|---|---|---|---|
| `s4u16k_revA` | Saturn 4 Ultra 16K Rev A | `V1.5.9` | `zhinengpai-3dbs009` | `15120×6230` | `220 mm` | Tak (`HAS_HEATER=1`) | SoC `pwm0` (`hw_id=0`) | UART `5 Hz` / IRQ `40 Hz` |
| `s4u16k_revB` | Saturn 4 Ultra 16K Rev B | `V1.5.7B` | `zhinengpai-3dbs009s` | `15120×6230` | `220 mm` | Tak (`HAS_HEATER=1`) | FPGA PWM0 (`hw_id=4`) | UART `5 Hz` / IRQ `40 Hz` |
| `s4u12k_revA` | Saturn 4 Ultra 12K Rev A | `V1.5.3` | `zhinengpai-3ds006` | `11520×5120` | `220 mm` | Nie (`HAS_HEATER=0`) | SoC `pwm0` (`hw_id=0`) | CS1237 `40 Hz` |
| `s4u12k_revB` | Saturn 4 Ultra 12K Rev B | `V1.5.4B` | `zhinengpai-3ds006s` | `11520×5120` | `220 mm` | Nie (`HAS_HEATER=0`) | FPGA PWM0 (`hw_id=4`) | CS1237 `40 Hz` |
| `m5u_revA` | Mars 5 Ultra 9K Rev A | `V1.4.3` | `zhinengpai-3ds006` | `8520×4320` | `165 mm` | Nie (`HAS_HEATER=0`) | SoC `pwm0` (`hw_id=0`) | CS1237 `40 Hz` |
| `m5u_revB` | Mars 5 Ultra 9K Rev B | `V1.5.1B` | `zhinengpai-3ds006s` | `8520×4320` | `165 mm` | Nie (`HAS_HEATER=0`) | FPGA PWM0 (`hw_id=4`) | CS1237 `40 Hz` |

---

## 3. Funkcje wdrożone (Gotowe)

### 3.1 Platforma, bezpieczeństwo, aktualizacje i system
- [x] **6/6 targetów z kontraktem `SG_*` (`sgaddr.h`, `tools/targets.py`, `check_addrs.py`)** — 100% weryfikacji sygnatur (`1,378/1,378` słów), zero `#ifdef` na modele w modułach funkcji.
- [x] **Patch busy-loopów CPU (`tools/patch_cpu.py`)** — obniżenie obciążenia CPU na wszystkich 6 binarkach `chitu` (UI sleep, skan kamery, UDP poll, poprawka wznowienia po „low resin”).
- [x] **Tensometr 40 Hz na wszystkich drukarkach (`sglog.c`, `tools/patch_cs1237.py`, `gauge_mode.sh`)** — natywne 40 Hz CS1237 na 12K/M5U z 2-stopniowym filtrem anty-glitchowym (hold-off 10 próbek + rekurencyjna `median3`) oraz bezpieczny, przełączany na żywo z WebGUI tryb IRQ `5 Hz ↔ 40 Hz` na 16K.
- [x] **Upload plików `> 2 GB` (`sgtap.c`)** — poprawka limitu 2 GB w stockowym `chitu`.
- [x] **Pakowanie `app.gz.bin` → `/tmp/sgweb/index.html` (`tools/build_www.py`, `cfw_update.sh`)** — oszczędność miejsca na partycji `/customer` UBIFS (~`435 KB` zapasu pod OTA).
- [x] **1-Click WebGUI Wi-Fi OTA (`cfw_update.sh`, `tools/release.sh`, Cloudflare CORS proxy + fallback GitHub Pages)** — sprawdzanie wersji po stronie przeglądarki (drukarka offline), weryfikacja targetu i MD5, zachowanie hasła/profili, auto-reload przeglądarek, śledzenie `boot_id` (`RESTART PRINTER`).
- [x] **Windows CFW Builder (`tools/win_builder/`, `win_patches.zip`)** — auto-wykrywanie drukarki w LAN, auto-pobieranie najnowszych patchy delta z GitHuba, weryfikacja MD5 na pendrive FAT32, opcja 40 Hz / Recover 5 Hz dla 16K.
- [x] **Ochrona ustawień i Wi-Fi (`machguard.tcl`, `machlib.tcl`, `stock_restore.sh`)** — naprawa stockowego błędu resetu kalibracji/Wi-Fi (walidacja CRC + kroczące kopie zapasowe) oraz bezpieczny powrót do stocka.
- [x] **Prywatność i diagnostyka (`sgwebd.tcl`, `sgsys.c`)** — blokada Elegoo Cloud / OTA z przełącznikiem na żywo bez restartu, Profile Konfiguracji v2 (`#sgprof 2`), zredagowane paczki `/api/diag` (ukrywanie SSID/haseł Wi-Fi i kluczy RTM), monitory CPU/RAM/Storage i regulacja `UI loop sleep`.
- [x] **Strona GitHub Pages i instrukcja OrbitOS (`tools/build_pages.py`, `docs/user_manual.html`)** — landing page Midnight Glass, galeria zrzutów ekranu, `manual.html` ze stałymi opisowymi kotwicami (slugami `#dynamic-wait`, `#anti-warp` itd., wsteczna kompatybilność `#ch-N` + automatyczna walidacja linków w `tools/check_www.sh`), metadane SEO/JSON-LD.

### 3.2 Zamknięta pętla ruchu 40 Hz (Wait, Tilt, Lift, oś Z)
- [x] **Dynamic Wait (`sgwait.c`)** — real-time detekcja ustania przepływu żywicy (do `0.6 s`) z regresją OLS + kontrolą krzywizny 3-oknowej, odrębnymi regułami dla warstw bazowych/raftu, skracaniem `min_wait` na cienkich podporach i boostem przy skoku wysp, **`0 s` pre-arm** dla plików ze zerowym `rest_time_after_drop`, **Wait & Heat** (16K) oraz narzędzie dry-run **Wait Times Testing** (`sgwtest.c`).
- [x] **Unified Tilt Control — `Tilt Speed Profile` (`sgtilt.c`)** — naprawa stockowego błędu 2-stopniowego tiltu (TMC5130/fq6630), profile 1/2-stopniowe Release i Return (`10–144 °/s`, blok `1..N` i `>N`, działanie także w trybie Fast przez `T_PROFPTR`), **Slow Layers** per plik z opcjonalnym sygnałem dźwiękowym, ręczny **X Move** oraz **Quiet Tilt Motor** (`PWM_FREQ 1→0`, ~31 kHz).
- [x] **Dynamic Lift + Auto-Slow (`sgdl.c`, `sgtilt.c`)** — adaptacyjna prędkość startu odrywania (`10 °/s` → sufit) z deadbandem `75–100%` limitu, proporcjonalnym krokiem w dół, łagodnym ramp-upem `+6%` i pre-spowolnieniem **Auto-Slow** przy nagłym skoku pełnej wyspy (`max_island_cm2`) z zamkniętopętlowym *early-exit* (`< 55%` limitu) i płynnym soft-handoffem na warstwie `N+1`.
- [x] **Dynamic Tilt — Adaptacyjny kąt skoku (`sgpeel.c`, `sgtilt.c`)** — zunifikowany detektor oderwania (Option A, wspólny dla Lift i Tilt), płynne hamowanie sprzętowe `VMAX = 0` i synchronizacja `axis->cur_steps` (`45°–140°`), **Geometry Gate** z RLE (dźwignia zawiasu + ochrona wieloczęściowa), kalibrowana podłoga wyporności z masy stołu (`0.27 × plate_g` + live `sp_peakmin_with_buoy`), `reb_lost` / `sec_pull` guard, `skip_vfast` (limit `50 °/s` przed hamowaniem), opcjonalny **Snap-off finish (`12°`)**, 18 kodów przyczyny zatrzymania (`tilt_reason`), logowanie `peel_log.csv` + per-job `.peel.csv.gz`.
- [x] **Full Auto Tilt Control & Waveform Scanner (`sgauto.h`, `sgcurve.h`, `sgtilt.c`, `sgpeel.c`, `sgdl.c`, `sgwait.c`, WebGUI)** — nieinwazyjna nakładka `Full Auto | Manual` z presetami `Delicate / Balanced / Fast`, dynamiczny limit siły `g/cm² × eff_peel_cm2`, `Auto-N` (raft), SNR-adaptacyjne parametry, adaptacyjne prędkości Release/Return, automatyczna koordynacja z Suction Cup Detector i Dynamic Wait, analiza fali oderwania `F(θ)` (`Peel Curve`, `shape_r`, `work`, `chatter`, `M-peak`), panel Cool Cyan + `Peel Curve` & `Signals` na Overview.
- [x] **Manual v2 i profile żywic** — wczytywanie ustawień Delicate, Balanced lub Fast do ręcznej edycji, powiązanie Tilt i Wait z profilem żywicy oraz ochrona warstw bazowych przez Auto-N także przy wyłączonym Dynamic Lift.
- [x] **Z Single Rise (`sgzlift.c`)** — zastąpienie stockowego wolnego 2-etapowego kroku Z (`0.05 mm/s`) jednym płynnym podnoszeniem podczas powrotu kadzi (`0.05–5.0 mm/s`).
- [x] **Z-Axis Lift & Homing Control (`sgmach.c`, `sgheat.c`, `sgweb.c`, WebGUI)** — konfigurowalna prędkość podnoszenia Z po druku / pauzie / stopie / manualu (`1–12 mm/s`), tryb podnoszenia po druku (`Relative +mm` / `Always to Top`, `10–maxz mm`) oraz prędkość bazowania Z (`2–10 mm/s`, dotyk końcowy stałe `1.0 mm/s`), z trwałym zapisem `H_SAVEMACH` i auto-backupem `/api/zmotion`.
- [x] **Plate Control & Z Monitor (`sgheat.c`, `sgzmon.c`)** — ręczny jog Z (`100 / 10 / 1 / 0.1 mm`), `Top`, `Floor` (`3 mm` / `6 mm` Flex Plate), natychmiastowy `Stop`, monitoring kroku Z w µm per warstwa oraz rejestr `LEVELS.csv`.

### 3.3 Silnik RLE w locie, optyka, żywice i kalibracja
- [x] **Podgląd warstwy i metryki wysp RLE (`sglayer.c`, `sglayer_cc.h`)** — pasywny dekoder SPI RLE generujący `640×360` podgląd na żywo (`/tmp/sgweb/layer.pgm`), `cm2`, `ymin`/`ymax`, `zones`, natywną szerokość cięciwy (`chord_mm`), `mono` oraz pełnorozdzielczościowy Union-Find bez alokacji dla **`max_island_cm2`, `island_count`, `max_island_ymax`**.
- [x] **True 2-Stage Elephant Foot Compensation (`sgefc.c`, `sgefcalg.h`)** — dzielenie warstw bazowych i przejściowych w locie w strumieniu SPI RLE na 2 osobne ekspozycje **Core → Edge** (bez ponownego cięcia w slicerze), plus tryby *1-Stage Erosion*, *1-Stage Edge Dimming*, generator **6-strefowej kalibracji EFC** oraz interaktywny diagram osi czasu ekspozycji.
- [x] **Anti-Warp Streaming SPI Engine (`sgaw.c`, `sgawalg.h`, `sgawprobe.c`, `sgefc.c`, `07_anti_warp.js`, `12_calibration.js`)** — 2/3-pass partial exposure w locie w strumieniu SPI RLE (wyspy → mosty → wypełnienie) z historią overhangów warstwy `N-1`, zakładką Calibration Zone oraz proceduralnym generatorem `.goo` testu płaskości A/B dla 12K/16K/M5U.
- [x] **Obsługa otwartego formatu LUMEN `v1.0` (`mods/src/sgtap/sglumen/`, `sglumen_rt.c`, `sgtap.c`, `sgwebd.tcl`, WebGUI)** — streamingowy dekoder C (`sglumen`, ~66 KB stripped, glibc 2.28), wirtualne `.goo` w RAM (`/tmp/sgweb/vgoo/`), wstrzykiwanie SPI `sglumen_rt.c` + `MULTI_SECTOR` oraz API `/api/lumen/*`.
- [x] **Per-Resin XY Shrinkage Compensation (`sgxyalg.h`, `sgefc.c`)** — niezależne skalowanie X/Y (`95–105%`) wokół środka stołu w locie w strumieniu RLE z trybami **Area-AA** (domyślny) i **Nearest** oraz detekcją przycinania krawędzi.
- [x] **Resin Profiles z mocą UV `%` i Manual Exposure (`sgexpo.c`, `sgwebd.tcl`, WebGUI)** — profile per żywica i wysokość warstwy (`bottom`/`normal` exposure, wait, **UV Power `30–100%`** na Rev A SoC i Rev B FPGA, EFC, XY Shrinkage), ostrzeżenie o rozbieżności profilu z plikiem `.goo`, nadpisywanie czasu naświetlania na żywo w trakcie druku.
- [x] **Exposure Calibration Studio (`12_calibration.js`, `sgmx.c`, `sgmxmask.h`)** — przeglądarkowy slicer `.stl`/`.goo`/`.ctb` w natywnej rozdzielczości LCD, 1–8 stref ekspozycji z wypukłymi **tabliczkami 3D** (`#1 1.85s · 35um · UV100%`), samouzbrajające się nagłówki `CFWMX`/`CFWEFC` przy ponownym druku, 1-click *Generate, Upload & Print*, **Spot Vat Clean** oraz **6-Zone LCD Test**.
- [x] **Guided Bed Leveling (`sglevel.c`, `14_leveling.js`)** — 7-krokowy kreator z niskosiłowym pomiarem krążka (`100–600 g`), miganiem celownika LCD bez UV, wyborem podniesienia stołu (40, 60 lub 100 mm), przelicznikiem obrotów śrub M4 (skok 0,7 mm) w notacji zegarowej **Klipper `HH:MM`** (z wieloobrotową spiralą), wbudowanym generatorem krążka oraz testem **Low-Force 4-Paper Check**.
- [x] **Force Sensor Calibration Wizard (`08_layout_cal.js`, `sgweb.c`)** — 5-krokowy kreator kalibracji nachylenia `K` (`raw/g`) i masy suchego stołu `PLATE`, wykres regresji liniowej oraz automatyczne odzyskiwanie uszkodzonego zera po starcie (*boot-zero recovery*).

### 3.4 Ochrona kuwety, grzanie, chłodzenie i kamera
- [x] **Vat Debris Guard & Manual Debris Test (`sgvat.c`, `sgweb.c`, WebGUI)** — 3-poziomowa ochrona przed resztkami w kuwecie przy starcie druku (uczenie `Z_base` z mediany 5 wpisów `LEVELS.csv`), **2-poziomowa ochrona uderzeń w fazie pre-print `HEAT` na 16K** (`ph == 11`), bezpieczne wycofanie wyłącznie w górę `vat_safe_lift_z()` (eliminacja klekotania `Z_STOP`) oraz delikatny ręczny test 20 Hz (`0.6 mm/s`, stop przy `~900 g`).
- [x] **Hybrid Suction Cup Detector + Squish Stress (`sglayer_cc.h`, `sglayer.c`, `sgpeel.c`, `sgdl.c`, `sgwait.c`, `sgtilt.c`, WebGUI)** — równoległy bezalokacyjny 4-spójny scanline Union-Find na pustkach (`struct lp_cav`, ~55 KB BSS), klasyfikator 40 Hz peel + hydrauliczny squish (`sp_suc_update`, `0=none / 1=vented / 2=suction`, zweryfikowany na żywo: 0/80 fałszywych alarmów na odpowietrzonym kielichu i 125/125 na nieodpowietrzonym), przełącznik `Suction Cup Protection` (`#dlsuc`, `dynlift suction 0|1`, `#sgprof 2`, cap `≤ 20 °/s` + rozszerzony Geometry Gate + ochrona settlingu), cichy bursztynowy popup `⚠ Suction Cup Detected` raz na wydruk z przyczyną *Why* i linkiem do Telemetry, veto przyssawki (`suction == 2`) dla reguł odklejenia, +5 kolumn w `peel_log.csv` (`max_cav_cm2`, `cav_cnt`, `max_cav_ymax`, `suction`, `squish_g`) oraz wykresy `Cavity` / `Squish Stress` i alerty w Telemetry Studio.
- [x] **On-Printer Detachment Guard, Auto-Pause & Buzzer (`sgpeel.c`, `sgtilt.c`, `sgvat.c`, `sgwait.c`, `sgwebd.tcl`, `13_telemetry.js`, WebGUI)** — 5-regułowy detektor oderwania bezpośrednio w `libsgtap.so` (`sp_det_fail_update`, m.in. `zeroDrop` dla części `≥ 0.20 cm²`, bramkowanie `< 1.85 × peak_min` / `< 190 g/cm²`, veto `squish_hold_g` + `suction == 2`, kill-switch `sgdet_disable`, kolumna `det_st` w `peel_log.csv`), tryby `Off / Alert / Auto-Pause` (headless lokalny SDCP `Cmd: 129` w `sgwebd.tcl`, zweryfikowany na żywo na 12K), opcjonalny brzęczyk, popup `#detachdlg` z czytelnym *Why*, podświetlanie w Telemetry Studio oraz przewodniki `docs/tilt_control_guide*.{md,html,pdf}`.
- [x] **Smart Vat Heating (16K) & Automated Resin Mixing (6/6) (`sgheat.c`, `sgheat_ctl.h`)** — uproszczone ciągłe grzanie kuwety (limit `45 °C`, *Warm-Up Plateau Guard*, watchdog 120 s i runaway guard 12 min, opcjonalny `#heat <0|1> <20..45>` per Resin Profile) + mieszanie żywicy osią Z przed drukiem (także inline na 12K/M5U bez grzałki).
- [x] **Smart Auto / Manual UV Cooling Fan 25 kHz (`sgfan.c`, `sgwait.c`, `sgwebd.tcl`, WebGUI)** — 3-trybowy kontroler wentylatora UV (`Off/Stock`, `Manual 35–100%`, `Auto` bez gałek `35→100%` w zakresie `30–40 °C` z 25 s EMA na `SG_UV_TEMP`, deadbandem `±3%` i 60 s wychładzaniem po druku), twardy bezpiecznik termiczny `40 °C` (`2 s` → `100%` do `≤ 36 °C`) + fail-safe czujnika w Auto i Manual, kickstart rozruchu oraz ultradźwiękowe PWM **25 kHz** usuwające fabryczny pisk 200 Hz na 12K/M5U.
- [x] **Flex Plate (`+3.0 mm`) (`sgmach.c`)** — jedno-klikowa kompensacja offsetu Z i objętości żywicy.
- [x] **Kamera na żywo i Auto-Timelapse (`sgcam.c`, `sgwait.c`)** — strumień RTSP → fMP4 bez narzutu CPU przy zamkniętym podglądzie, pełne wsparcie **iOS Safari (`ManagedMediaSource`)**, natywny fullscreen oraz **Auto-Timelapse** H.264 zsynchronizowany z warstwą powyżej `Z = 40 mm` z limitem 2 GB.

### 3.5 WebGUI, Mobile Cockpit i Telemetry Studio
- [x] **WebGUI po zakończeniu druku** — komunikat o udanym wydruku i uproszczone treści alertów. Format liczb uwzględnia wybór separatora tysięcy.
- [x] **Modułowy frosted-glass WebGUI (`mods/src/www/` → `tools/build_www.py`, `audit_gui.py --strict`)** — 6 motywów (`Midnight Glass`, `Carbon Amber`, `Space Graphite`, `Silver Frost`, `Titanium Mist`, `Sandstone Glass` + `Auto`), skalowanie HiDPI/2K/4K, pływający sidebar, tooltipy `#sgtip`, karty drag-and-drop, domyślne tryby `Simulator` przy bezczynności i `Live layers` w trakcie druku.
- [x] **Mobile Cockpit & Dedicated Camera Tab** — kompaktowy widok telefonu (`mob-compact`), 1-rzędowe zakładki Library, 1-ekranowe kreatory kalibracji, tryb Landscape Cockpit, fullscreen wykresów i osobna zakładka Camera.
- [x] **Telemetry Studio & 4K PNG Export (`13_telemetry.js`)** — zsynchronizowane wykresy z pełną obwiednią 40 Hz min/max, skondensowany 4-kartowy pasek KPI (`Print`, `Peel Force`, `Tilt & Lift`, `Wait & Health`), podgląd `Max Island` / `Islands` / `Peel Stress (g/cm²)`, pigułki anomalii, stabilny 5-kolumnowy Algorithm Inspector z natywnym `Peel Curve` (i pływającym podglądem na wykresie), odtwarzanie skompresowanych logów `.csv.gz` z historii lub drag-and-drop oraz 1-click eksport **4K UHD PNG** i CSV/ZIP.

---

## 4. Zaplanowana roadmapa (Do zrobienia)

### Faza A — Weryfikacja sprzętu i testy fizyczne *(Priorytet bieżący: P0)*
- [ ] **A.1 Testy żywiczne Anti-Warp + Full Auto Tilt (`s4u12k_revB`)**
  - Fizyczny wydruk kuponów testowych A/B Anti-Warp (2-pass vs 3-pass) oraz pełny wydruk z łączonym Full Auto Tilt + Anti-Warp; zebranie 2–3 logów `.peel.csv.gz` jako bazy pod detekcję częściowego oderwania (B.2).
  - Wspólny test Manual v2, ustawień Tilt/Wait z profilu żywicy i strefy kalibracji Anti-Warp.
- [ ] **A.2 Weryfikacja Mars 5 Ultra na żywym wydruku (`m5u_revA` / `m5u_revB`)**
  - Na logach z wydruku sprawdzić próg wyporności `SG_PEEL_PEAKMIN = 180 g` i skalowanie siły ściskania `sq_scale = 0,625`, w tym progi estymatora lepkości.
- [ ] **A.3 Odbudowa Windows CFW Builder `.exe` po kolejnym release (`v1.5.5+`)**
  - Publikacja zaktualizowanego `docs/user_manual.html` na GitHub Pages (`publish-updates.yml`) oraz przebudowanie `.exe` (`build-windows-app.yml`).

### Faza B — Zaawansowana inteligencja fizyki druku *(Priorytet: P0–P1)*
- [x] **B.1 Tryb Full Auto Tilt Control (`sgauto.h`, `sgcurve.h`, `sgtilt.c`, `sgpeel.c`, `sgdl.c`, `sgwait.c`, WebGUI)** — *Wdrożone (`7a7b18a` + UI Cool Cyan).*
- [ ] **B.2 Wykrywanie częściowego oderwania (*Partial Detachment*) z fali `F(θ)` (`sgcurve.h`, `sgpeel.c`, `sgtilt.c`, WebGUI)**
  - Wykorzystanie liczonych już przez Waveform Scanner flag `SGCURVE_F_WORK_DROP` (spadek pracy rwania `work/cm² > 45%` przy stabilnym RLE) i `SGCURVE_F_SHAPE_SHIFT` (`shape_r < 72%`) do wykrywania oderwania części obiektów ze stołu wieloczęściowego (gdy pozostałe modele nadal generują 1–2 kg oporu i klasyczny Detachment Guard nie widzi „pustego stołu”).
  - **Warunek wdrożenia:** kalibracja progów na 2–3 czystych logach `.peel.csv.gz` (odporność na wyjazd stołu ponad taflę żywicy przy `Z ≈ 12 mm`).
- [ ] **B.3 Live Unsupported Island Detector (`sglayer.c`, `sgaw.c`, `sgweb.c`, WebGUI)**
  - Ponowne wykorzystanie bufora maski warstwy `N-1` (już istniejącego w silniku Anti-Warp) do wykrywania w locie nowo pojawiających się wysp o zerowym pokryciu z warstwą poprzednią (niepodparte „pływające” wyspy) — ostrzeżenie w Telemetry / na żywo i opcjonalne pre-spowolnienie warstwy.
- [ ] **B.4 Adaptive Anti-Warp (sterowany geometrią warstwy) (`sgaw.c`, `sglayer.c`, WebGUI)**
  - Automatyczne włączanie dzielenia ekspozycji Anti-Warp tylko na warstwach o dużym polu / długiej cięciwie (`max_island_cm2` / `chord_mm` powyżej progu), bez wydłużania czasu naświetlania drobnych podpór i detali.
- [x] **B.5 Full Auto Tilt Physics v2 + wizualizator logów 2D/3D (`sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgtilt.c`, `tools/analysis/log_audit.py`)**
  - [Plan PL](plan_tilt_physics_v2_PL.md) / [EN](plan_tilt_physics_v2.md) — limit zależny od szyjki, anti-windup, ochrona vfast, kompensacja hamowania, adaptacyjny Return S2 i Dynamic Wait.
- [ ] **B.5a Porównanie 12K i 16K** — wydruk referencyjny na 12K Rev B przeszedł kontrolę jakości. Pozostaje porównanie z 16K. Test Mars 5 Ultra opisano w A.2. Adaptacyjna pauza po UV pozostaje opcjonalna.
- [x] **B.6 [Tilt Physics v2.1](plan_tilt_physics_v2.1_PL.md) — etapy 0–4**
  - Kalibracja bloomingu, nowe limity i prędkości presetów, Dynamic Wait zależny od geometrii oraz wspólny dla Manual i Full Auto minimalny kąt tiltu potrzebny do napływu żywicy pod model z uwzględnieniem następnej warstwy.
  - Poprawiona detekcja drgań (`chatter`), początkowe oszacowanie hamowania i wagi wskaźnika lepkości (60/30/10). Tilt Sim Lab skalibrowany na 7 sesjach.
  - Na `s4u12k_revB` wydruk `DD_Pumpkin_Lychee` po wyrównaniu czasu ekspozycji był o 9,5% krótszy. Liczba zdarzeń `WAIT_MAX` spadła z 8 do 0, a `LOW_Z_FAST_RETURN` z 11 do 0.
- [ ] **B.7 [Tilt Physics v2.2](plan_tilt_physics_v2.2_PL.md) — plan**
  - Zapisywać `visc_idx` i `visc_tail_ms` dla każdej warstwy w `peel_log.csv`, dodać ich odczyt w Tilt Sim Lab i wykres `visc_idx` w Telemetry Studio.
  - Zebrać 2–3 logi z jednej drukarki na żywicach o różnej lepkości, następnie sprawdzić, jak ograniczyć wpływ powierzchni wyspy na ocenę lepkości.
  - Ocenić łagodne zwalnianie po wykryciu drgań na kolejnych warstwach. Opcjonalnie przygotować raport o hamowaniu.

### Faza C — Powiadomienia, Smart ETA, historia wydruków i PWA *(Priorytet: P1)*
- [ ] **C.1 Lokalne powiadomienia i webhooki (`sgwebd.tcl`, WebGUI System)**
  - Opcjonalny lokalny klient HTTP dla **ntfy**, **Telegram**, **Discord** i ogólnego JSON POST (**Home Assistant**): start/koniec/pauza druku, Alert Odklejenia, alert przyssawki, kamień milowy (np. 50%) + opcjonalny snapshot z `sgcam`.
- [ ] **C.2 Smart ETA i licznik zaoszczędzonego czasu (`sglog.c`, `sgweb.c`, WebGUI)**
  - Realistyczne ETA z ruchomego okna ostatnich `N` warstw (uwzględniające Dynamic Wait, Dynamic Tilt, Anti-Warp i Z Single Rise), wyświetlana realna godzina końca (`Ends HH:MM`) oraz licznik czasu zaoszczędzonego względem stocka.
- [ ] **C.3 Historia wydruków `history.jsonl` i zużycie żywicy (`sglog.c`, `sgwebd.tcl`, WebGUI)**
  - Lekki dziennik JSON po każdym wydruku (czas rzeczywisty, czas zaoszczędzony, szacowane zużycie żywicy `∑ cm² × h` w `ml`, max `peak_g`, średni `Sep°`, status `OK / Aborted / Alert`) + widok porównawczy w WebGUI.
- [ ] **C.4 Wsparcie PWA i podgląd timelapse w przeglądarce (`mods/src/www/`)**
  - `manifest.json` i ikony trybu standalone (iOS/Android) oraz odtwarzanie zapisanych timelapse'ów bezpośrednio w WebGUI.

### Faza D — Diagnostyka materiałów, FEP i zamknięta pętla termiczna *(Priorytet: P1–P2)*
- [x] **D.1 Wskaźnik lepkości żywicy (*Squish Viscosity Index*) + Auto-Heat feedback (`sgauto.h`, `sgheat_ctl.h`, `sgheat.c`, `sgwait.c`, `sgtilt.c`, `sgweb.c`, `sgwebd.tcl`, WebGUI)**
  - Bezinercyjny estymator lepkości z ogona krzywej `wait_bins` (`t_tail` od `+0.3 s` + `r500` + `wait_s`, działa w Manual i Full Auto, veto na `suction == 2`, osobna kalibracja Low-Z vs korpus) z klasyfikacją z histerezą `Thin / Normal / Viscous / Heavy` i trendem; na 16K przełącznik *Viscosity Auto-Heat Boost* w karcie grzania (`+2 °C` do `+6 °C` / max `40 °C`, cooldown 10 min, tylko RAM) oraz sugestia 1-click `+3 °C`.
- [ ] **D.2 Smart FEP Health & Aging Predictor (`sgpeel.c`, `sglog.c`, `sgwebd.tcl`, WebGUI)**
  - Długoterminowy trend zużycia folii (skumulowane pole `m²`, dryft `FEP stretch°`, wzrost `chatter` i `peak_g / cm²` na warstwach referencyjnych) + przycisk *"Reset after FEP change"*.
- [ ] **D.3 Consumables Tracker (`sglog.c`, `sgwebd.tcl`, WebGUI)**
  - Licznik godzin świecenia UV LED / LCD, przebiegu osi Z (`m`), cykli tiltu i szacowanej ilości żywicy pozostałej w kuwecie (`ml`).
- [ ] **D.4 Exotherm / Large-Area UV & Cooling Guard (`sgexpo.c`, `sgfan.c`, `sglayer.c`)**
  - Wykorzystanie realnego pola `cm2` z RLE + `SG_UV_TEMP` do prewencyjnego podbijania wentylatora UV (i opcjonalnej krótkiej przerwy chłodzącej / korekty UV %) po serii bardzo dużych pełnych warstw.

### Faza E — Quality of Life i kreatory *(Priorytet: P2)*
- [ ] **E.1 Smart Vat Clean — tryb „zatop stary support” (`sgdisp.c`, `sgheat.c`, WebGUI)**
  - Automatyczny zjazd Z na bezpieczną wysokość przed naświetleniem Spot/Full Vat Clean, aby stary support wtopił się w błonę jako uchwyt do zdjęcia bez skrobania FEP-a.
- [ ] **E.2 Sekwencja ociekania po druku (*Post-Print Warm Drain / Drip Routine*) (`sgheat.c`, `sgwebd.tcl`, WebGUI)**
  - Opcjonalne zatrzymanie stołu tuż nad kuwetą po wydruku (na 16K z podtrzymaniem grzałki przez `10–15 min`), aby żywica dokładnie ściekła przed myciem.
- [ ] **E.3 Szybki *Pre-Flight Check* plików `.goo` / `.ctb` / `.lumen` (`mods/src/www/`)**
  - Analiza nagłówka przed startem: ostrzeżenie o niezgodnej wysokości warstwy/rozdzielczości LCD z aktywnym *Resin Profile*, estymacja zużycia żywicy (`ml`) i status zabezpieczeń.
- [ ] **E.4 1-Click „New Resin Wizard” (`mods/src/www/`)**
  - Prowadzony kreator nowej żywicy spięty z istniejącymi narzędziami: Ekspozycja (6 stref) → EFC → XY Shrinkage → Anti-Warp A/B → zapis gotowego profilu `#sgprof` (razem z `UV%`, `#heat` i sugerowanym presetem `Full Auto`).
- [ ] **E.5 Dopracowanie górnego paska Telemetry (`mods/src/www/`)**
  - Uporządkowanie górnej belki wyboru logów/presetów w zakładce Telemetry Studio (spójność z nowym 4-kartowym KPI i 5-kolumnowym Algorithm Inspector).
