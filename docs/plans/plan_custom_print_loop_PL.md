# Plan architektoniczny: Lookahead `.goo`/`.ctb`, kontrola osi Z i Custom Print Loop

> **Status:** Szkic architektoniczny (v1)  
> **Zakres:** `saturn-4-Ultra-12K-16K-CFW` (OrbitOS) — wszystkie 6 targetów (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`)  
> **Założenie nadrzędne:** **bez przepisywania całego `chitu`** — zachowujemy stockowy ekran dotykowy, SDCP v3 (`:3030`), Wi-Fi, homing, poziomowanie i strażnik ciał obcych, opierając się na `libsgtap.so` oraz zweryfikowanych prymitywach HAL `chitu` z [`mods/src/sgtap/sgaddr.h`](../../mods/src/sgtap/sgaddr.h).

---

## Przegląd architektury docelowej

```mermaid
flowchart TD
    FILE[".goo / .lumen / .ctb na eMMC lub USB"] --> LA["1. Lookahead (.goo + .lumen + .ctb)<br/>sglookahead.h + sglayer_cc.h + cechy 2.5D"]
    LA -->|"ring-buffer w RAM<br/>(fallback: sglayer.c SPI)"| CPL["3. Custom Print Loop (sgcpl.c / sgcpl_fsm.h)<br/>podmiana handlerów P+0x90/0xa0/0xb0 (zero patcha .text!)"]
    SG["Tensometr (40 Hz CS1237 / 5 Hz UART)"] --> CPL
    CPL --> Z["2. Oś Z: Z-Squish + Hybrydowy Z-Lift<br/>SG_Z_MOVE / SG_Z_STOP / SG_Z_PTR"]
    CPL --> WAIT["Dynamic Wait + Tare + Heater Gate<br/>sgwait.c / sgheat_ctl.h"]
    CPL --> UV["LCD + UV / EFC / Anti-Warp / Multi-Expo / LUMEN<br/>dsp_stream_raw + SG_MX_UVON"]
    CPL --> TILT["Tilt Peel (bez hakowania T_PROFPTR)<br/>SG_T_MOVE / SG_T_WREG / sgpeel.c / sgdl.c / sgauto.h"]
    CPL -.->|"sgcpl_disable / błąd / nieznany tryb"| STOCK["Stockowa funkcja warstwy chitu<br/>(natychmiastowy fallback)"]
```

---

## 1. Lepszy lookahead i geometria z wyprzedzeniem (pre-scanner `.goo` / `.ctb`)

### 1.1 Co dokładnie robimy
Zamiast opierać decyzje Tilt/Wait wyłącznie na pasywnym podsłuchu `/dev/spidev0.0` w `sglayer.c` (który widzi dopiero warstwę `N` w momencie wysłania na LCD, a lookahead `N+1` jest ograniczony do pojedynczego bufora), wprowadzamy **asynchroniczny pre-scanner pliku druku** działający jako lekki proces pomocniczy (worker out-of-process) od chwili otwarcia pliku druku przez `chitu`.

1. **Uruchomienie skanera (Etap 1 — `.goo` oraz `.lumen` od pierwszego dnia, bez nowych binarek na `/customer`):**
   - **`.goo`:** po przechwyceniu ścieżki otwieranego pliku `.goo` (`/media/mmcblk0p3/` lub `/media/sd*`) przez hooki `open()`/`csv_open()` (`sgtap.c` / `sglog.c`), `sglookahead_rt.c` uruchamia z writer ticka lekki, odłączony wątek o niskim priorytecie (`nice(15)`, stos `128 KB`, bufor roboczy `sgla_ctx_t` ~174 KB alokowany wyłącznie na czas druku `.goo` i zwalniany natychmiast po zakończeniu / skanowaniu). Zero zależności od `zstd`, zero dodatkowych binarek na ciasnej partycji `/customer` UBIFS (~828 KB wolnego na `s4u12k_revB`).
   - **`.lumen` (single-sector i `MULTI_SECTOR`):** `sglookahead_rt.c` uruchamia niezależny proces `nice(15)` `sglumen serve <plik.lumen> --maxrun <SG_RLE_MAXRUN>` na własnym strumieniu `zstd` (zero przewijania zstd i zero blokowania wątku druku `sglumen_rt.c`), skanując **pełne okno 8 warstw do przodu (`N..N+8`)** przez `sgla_scan_fpga_rle_multi()` i natychmiast usuwając plik tymczasowy `/tmp/sgweb/la_lum.rle*` w tmpfs; dodatkowo zachowany jest fallback 1-warstwowy z `sglumen_rt.c`. Zero zmian w binarce `/customer/mod/sglumen`.
   - **`.ctb` v4/v5 (Etap 5):** docelowo podłączany pod ten sam kontrakt `la_ring` (opcjonalnie jako worker out-of-process wzorem `sglumen_rt.c`).
2. **Dekodowanie okna przesuwnego `N .. N+K` (`K = 8`, ring-buffer `16` warstw):**
   - Czysto-C streamingowy parser nagłówka i warstw `.goo` V3.0 (`sglookahead.h`, weryfikacja magica `V3.0` / `DLP`, odrzucanie proxy `CFWLUM `, 100% zgodna z `chitu` `0x6c664..0x6caa0` maszyna stanów RLE w tym opkody delta `0x80..0xbf`, weryfikacja markera `0x55` i sumy kontrolnej `(uint8_t)(~sum)`), a dla `.lumen` dekoder FPGA half-row RLE (`sgla_scan_fpga_rle_buf` / `sgla_scan_fpga_rle_multi`).
   - Każda warstwa przechodzi przez **ten sam czysty algorytm CC i kawitacji** z `sglayer_cc.h` (zero duplikacji logiki geometrii).
3. **Cechy międzywarstwowe (2.5D) liczone z wyprzedzeniem:**
   - **Diff `N` vs `N-1` oraz `N+1` vs `N`** na masce bitowej `640×360` (1 bit/px = `28.8 KB`/maskę): dokładne `new_area_cm2` (nawisy i nowe wyspy bez podparcia), `vanished_area_cm2` (koniec tratwy / zamknięcie komory), `overlap_ratio = |A_N ∩ A_{N-1}| / |A_N|`.
   - **Klasyfikacja strukturalna okna `N..N+K`:**
     - **Wyjście z raftu z wyprzedzeniem (`SGLA_F_RAFT_EXIT_SOON`)** — dokładny numer warstwy końca tratwy (`raft_exit_layer`) znany kilka warstw wcześniej, zamiast reaktywnego wykrywania po fakcie w `sgauto.h`.
     - **Szyjki supportów z wyprzedzeniem (`SGLA_F_NECK_AHEAD`)** — wykrycie sekwencji: stabilne małe wyspy (`max_isl_cm2 < 0.8 cm²`, `isl_cnt >= 2`) → w `N+1..N+3` gwałtowny wzrost pola (`area_jump`) i `new_area_cm2 >= 1.0`.
     - **Nawisy (`SGLA_F_OVERHANG_AHEAD`) i skoki powierzchni (`SGLA_F_AREA_JUMP_AHEAD`)** oraz **ciągłość komór (`SGLA_F_CAV_PERSIST`, `cav_streak >= 3`)** przed pojawieniem się skoku siły na tensometrze.
4. **Transport danych, tryb shadow i fallback:**
   - W Etapie 1 `sglookahead_rt.c` działa wyłącznie w trybie **shadow** (obserwacja bez ingerencji w Tilt/Wait/Lift): publikuje `"la"` w `live.json` i porównuje `file_cm2`/`file_ymax` względem `sglayer_geom_ex(&spig, 0)` w trakcie aktywnego UV (`la_max_dcm2`, `la_max_dym`, `la_mismatch_n`).
   - Docelowo `sp_latch_geom()` najpierw odpytuje `lookahead` dla warstwy `N` i podglądu `N+1..N+8`; jeśli plik jest nieobsługiwany (np. `.ctb`/`.prz`, proxy `CFWLUM `) albo skaner nie zdążył, **przezroczyście wraca do `sglayer_geom_ex()` ze SPI**.

### 1.2 Prymitywy i pliki w repo
| Obszar | Pliki / symbole w repo | Rola |
|---|---|---|
| Wykrycie pliku i sesji | `mods/src/sgtap/sgtap.c`, `mods/src/sgtap/sglog.c` (`print_file`, `sgmx_on_print_file`, `sglumen_on_print_file`) | Przechwycenie pełnej ścieżki `.goo`/`.ctb` i cyklu życia wydruku |
| Wzorzec workera IPC | `mods/src/sgtap/sglumen_rt.c` | Bezpieczne dla `fork`/`vfork` uruchamianie workera z writer ticka i bufor w `/tmp/sgweb/` |
| Geometria CC / kawitacje | `mods/src/sgtap/sglayer_cc.h`, `mods/src/sgtap/sglayertest.c` | Współdzielony algorytm wysp i pustek + testy hostowe ASan/UBSan |
| Fallback i walidacja | `mods/src/sgtap/sglayer.c` (`sglayer_geom_ex`) | Podgląd live `layer.pgm`, fallback SPI, porównanie `cm2`/`ymax` |
| Konsumenci | `mods/src/sgtap/sgauto.h`, `mods/src/sgtap/sgpeel.c`, `mods/src/sgtap/sgwait.c` | Konsumpcja `sg_geom_lookahead_t` |
| Kontrakt sprzętu | `mods/src/sgtap/sgaddr.h` (`SG_LCD_*`, `SG_STREAM_MIRX/Y`) | Spójność wymiarów fizycznych i orientacji osi Y względem zawiasu tiltu |

### 1.3 Główne ryzyka i pułapki
- **Orientacja osi X/Y względem zawiasu tiltu:** kolejność pikseli w `.goo` różni się od lustrzanego strumienia SPI (`SG_STREAM_MIRX = 1`, `SG_STREAM_MIRY = 1`). Błąd odbicia Y odwróci dźwignię `lever(y)` w modelu reflow i zepsuje `Geometry Gate`. Obowiązkowa walidacja `file_ymax` vs `spi_ymax` w trybie shadow.
- **CPU na SSD202D (dual-core Cortex-A7):** pełna klatka 16K (`15120×6230`) jest kosztowna w dekodowaniu. Worker musi działać z `nice(15)` / `SCHED_IDLE`, dekodować przyrostowo okno `N+1..N+K` i nie alokować dużych buforów w procesie `chitu`.
- **Budżet `/customer` UBIFS (~828 KB wolnego na `s4u12k_revB`):** logikę pre-scannera najlepiej wpiąć jako podkomendę istniejącej binarki `/customer/mod/sglumen` (`-Os`) albo mały moduł statyczny bez nowych ciężkich zależności.
- **Odmontowanie USB:** po końcu/anulowaniu druku worker musi natychmiast zamknąć deskryptor pliku w `/media/sd*`.
- **Warianty szyfrowane `.ctb`:** nieznany wariant nagłówka/szyfrowania = natychmiastowy, cichy fallback do `sglayer.c`.

### 1.4 Kolejność kroków wdrożenia
1. Parser `.goo` w czystym C + adapter do `sglayer_cc.h` + test hostowy ASan/UBSan sprawdzający zgodność `cm2`, `max_island_cm2`, `ymin`/`ymax` względem `sglayer.c` (uwzględniając `SG_STREAM_MIRX/Y`).
2. Tryb **shadow** na `s4u12k_revB` (tylko logowanie różnic `file_*` vs `spi_*`, bez wpływu na sterowanie) — potwierdzenie `< 1%` rozbieżności.
3. Podpięcie cech 2.5D (`N+1..N+8`) do `sgauto.h` i `sgwait.c` (wcześniejsze wyjście z raftu, pre-arming `neck_guard` i `overhang_guard`).
4. Rozszerzenie parsera o `.ctb` v4/v5 pod tym samym kontraktem `lookahead.bin`.

---

## 2. Kontrola osi Z w trakcie warstwy (Z-Squish w zamkniętej pętli + hybrydowy Z-Lift)

### 2.1 Co dokładnie robimy
Obecnie `sgzlift.c` jedynie scala dwa ruchy Z poprzez nadpisanie `P + ZL_LIFTP` / `P + ZL_LSPD`, a `sgwait.c` wyłącznie skraca czas czekania `P + W_WAIT`. Pełna kontrola osi Z jest **niezależna od formatu pliku druku** (działa identycznie dla `.goo`, `.lumen` i `.ctb`) i opiera się na prymitywach HAL (`SG_Z_MOVE`, `SG_Z_STOP`, `SG_Z_PTR`), które są już sprawdzone bojowo w `sgheat.c` (Resin Mixing) i `sglevel.c` (Guided Bed Leveling z zatrzymaniem z tensometru).

#### A. Closed-Loop Z-Squish (kontrolowany docisk / redukcja bloomingu)
Zamiast zjeżdżać na `Z_target` ze stałą prędkością i czekać 2–10 s na rozładowanie ciśnienia Stefana:
1. **Faza A — Szybki dojazd:** `SG_Z_MOVE(0, 0, Z_target + z_cushion, v_fast)` (`z_cushion = 0.30..0.80 mm` wyliczone z lepkości i powierzchni warstwy).
2. **Faza B — Squish sterowany tensometrem:**
   - **40 Hz (CS1237 na 12K/M5U oraz 40 Hz IRQ na 16K):** pętla 20–40 Hz utrzymuje siłę kompresji `F_comp <= F_cap` (np. `400–800 g`, poniżej progu ugięcia sprężystego ramienia Z). Przekroczenie `F_cap` → natychmiastowe `SG_Z_STOP(0)` → krótkie odczekanie na spadek `dF/dt` → kolejny mikro-krok w dół do `Z_target`.
   - **Tryb 5 Hz (stock UART 16K):** nie jest obsługiwany przez Z-Squish — kontroler wymaga tensometru `>= 20 Hz` i przy 5 Hz czysto deleguje do stocka (`SGZC_FALLBACK`).
3. **Faza C — Krótki settle:** po osiągnięciu `|Z_now - Z_target| <= 1 krok (0.625 µm)` czekamy tylko na spadek `|dF/dt| <= 15 g/s` (skalibrowany w Tilt Physics v2.1 próg zero-blooming).

#### B. Hybrydowy Z-Lift + Tilt Peel
- Dla typowych warstw: szybki, czysty Tilt.
- Gdy pre-scanner (pkt 1) lub detektor przyssawki (`sp_suc_update` w `sgpeel.c`) wykryje zamkniętą komorę, duży monolit albo gdy `F_peel` zbliża się do limitu mimo redukcji prędkości:
  - **Z-assist (po/podczas końcówki tiltu):** `SG_Z_MOVE(0, 0, Z_target + h_extra, v_lift)` (`h_extra = 2..5 mm`), a następnie powrót na `Z_next` przez Z-Squish.
  - **Z-pre-tension (opcjonalnie):** mikro-podniesienie `0.2–0.5 mm` przed/na starcie tiltu dla odklejenia krawędzi przedniej.

### 2.2 Twarde zabezpieczenia mechaniczne i LCD (obowiązkowe)
| Zabezpieczenie | Zasada | Implementacja |
|---|---|---|
| **Ochrona szyby LCD (dolny limit Z)** | Nigdy nie wydać `SG_Z_MOVE` poniżej `max(Z_zero, Z_layer_target - 0.02 mm)` | Twardy clamp w `sgz_hal.h` przed każdym `SG_Z_MOVE` |
| **Ochrona górnego krańca Z** | `Z_target + h_extra <= SG_Z_MAX_MM - 2.0 mm` (`218 mm` S4U, `163 mm` M5U) | Twardy clamp z `SG_Z_MAX_MM` |
| **Interlok Z ↔ Tilt** | Zjazd poniżej `Z_target + 3.0 mm` dozwolony wyłącznie przy tilcie na `0°` (`|XACTUAL| <= 2 kroki`) | Odczyt `SG_T_RREG(T_IDX, R_XACTUAL, &x)` przed fazą squish |
| **Twardy sufit siły (`F_hard_cap`)** | Niezależny od ustawień użytkownika limit (np. `<= SG_MS_FOREIGN` / `1500 g` ponad tarę) | Natychmiastowy `SG_Z_STOP(0)` + pauza wydruku + alert `debris` |
| **Watchdog świeżości tensometru** | Brak świeżej próbki ADC przez `0.5 s` (40 Hz) / `1.0 s` (5 Hz) | `SG_Z_STOP(0)` + przejście na bezpieczną, wolną prędkość stockową (wzorem `LVL_STALE_TICKS` w `sglevel.c`) |
| **Stan homingu i strażnika** | Brak własnych ruchów Z jeśli `!HB(p + SG_AX_HOMED)` lub `!SG_Z_ARMED` | Guard na wejściu |
| **Kasowanie luzu (backlash)** | Zjazd końcowy zawsze **z góry w dół** (ten sam kierunek co stock) | Nigdy nie kończyć na `Z_target` ruchem w górę |
| **Budżet mocy PSU (144 W na 16K)** | Brak jednoczesnego grzania kuwety z ruchem Z/Tilt | Rozszerzenie blokady `peel_phase` w `sgheat_ctl.h` / `sgwait.c` na fazy ruchu Z |

### 2.3 Prymitywy i pliki w repo
- `mods/src/sgtap/sgaddr.h` — `SG_Z_PTR`, `SG_Z_MOVE`, `SG_Z_STOP`, `SG_Z_ARMED`, `SG_Z_MAX_MM`, `SG_GAUGE_CS1237`, `SG_T_RREG`, `SG_MACH + 0x40`.
- `mods/src/sgtap/sglevel.c` — gotowy wzorzec zatrzymania Z z tensometru i watchdoga `LVL_STALE_TICKS`.
- `mods/src/sgtap/sgzmon.c` — `zm_now_mm()` i `zm_zero_mm()` (odczyt pozycji Z i bazowego zera).
- `mods/src/sgtap/sgheat.c` — istniejące wywołania `SG_Z_MOVE` / `SG_Z_STOP`.
- `mods/src/sgtap/sglog.c` — odfiltrowany strumień siły CS1237 (2-stage hold-off + `median3`).

### 2.4 Główne ryzyka i kolejność wdrożenia
- **Główne ryzyko:** wywołanie `SG_Z_MOVE` w trakcie gdy stockowy `chitu` sam planuje Z rozjedzie jego wewnętrzną maszynę stanów. Dlatego pełny Z-Squish i hybrydowy Z-Lift uruchamiamy **wyłącznie wewnątrz Custom Print Loop (pkt 3)**.
- **Kroki:**
  1. Wydzielenie wspólnego helpera `sgz_hal.h` (`z_now_mm()`, `z_move_safe()`, `z_stop_now()`, `z_is_idle()`) współdzielonego z `sgheat.c`, `sglevel.c` i `sgzmon.c`.
  2. Test na sucho (poza drukiem, bez żywicy) na `s4u12k_revB`: pomiar powtarzalności `Z_target` (`±1–2 µm`), latencji `SG_Z_STOP` i reakcji filtru CS1237.
  3. Wpięcie jako opcjonalna faza w `sgcpl_fsm.h` z własnym kill-switchem `/customer/mod/sgzctrl_disable` (domyślnie OFF do walidacji).

---

## 3. Custom Print Loop na HAL-u `chitu` (koniec hakowania `T_PROFPTR` i `W_EXPO`)

### 3.1 Co dokładnie robimy
Obecnie `libsgtap.so` steruje wydrukiem „z boku”, ścigając się ze stockową maszyną stanów `chitu`:
- `sgtilt.c` podmienia `T_PROFPTR` i vtable `t_ops[3]` (`t_move`), aby sterować prędkością i hamować tilt w locie;
- `sgwait.c` i `sgmx.c` nadpisują `P + W_WAIT` oraz `P + SG_PO_EXPO`, polując na `W_STATE == 2` i `W_EXPO == 1` z wątku 20 Hz (który potrafi przegapić 50 ms wait).

Zamiast przepisywać cały `chitu`, przejmujemy **jeden punkt wywołania: sekwencję pojedynczej warstwy** wewnątrz głównego wątku druku `chitu` — pomiędzy zdekodowaniem warstwy `N` a przejściem do warstwy `N+1`.

#### Sekwencja pojedynczej warstwy (`sg_custom_layer_run(P, layer)`)
1. **Sprawdzenie UI / SDCP (Pause / Stop / Error):** pomiędzy każdą podfazą sprawdzamy flagi pauzy/stopu w `P` i `SG_PSTATE`. Przy żądaniu Pause/Stop pętla bezpiecznie wygasza UV (`SG_MX_UVON(1, 0)`) i oddaje sterowanie do stockowej obsługi pauzy.
2. **Faza 1 — Z + Z-Squish:** odczyt `Z_target = HF(P + SG_PO_ZT)`, interlok tiltu `0°`, ruch `SG_Z_MOVE` + opcjonalna pętla Z-Squish (pkt 2).
3. **Faza 2 — Dynamic Wait + Tare + Heater Gate:** bezpośrednio w wątku warstwy (0 ms opóźnienia pollingu 20 Hz): detekcja `|dF/dt| <= prog`, opcjonalne tarowanie (`WT`), wyłączenie grzałki na 16K (`SG_HAS_HEATER`) z marginesem `W_REL_MS`. Aktualizacja `P + SG_PO_STATE` / `SG_PO_START` wyłącznie jako telemetria dla ekranu dotykowego i SDCP v3.
4. **Faza 3 — LCD + UV (1-pass oraz natywne multi-pass):**
   - **1-pass:** wysłanie klatki przez `dsp_stream_raw()` pod `SG_DSP_MUTEX` + `SG_DSP_CHAN(0)` (lub wykorzystanie już załadowanej), `SG_MX_UVON(2, uv_pwm)` → precyzyjny `clock_nanosleep(CLOCK_MONOTONIC, ...)` z kontrolą `Pause/Stop` i `SG_UV_TEMP` → `SG_MX_UVON(1, 0)`.
   - **Multi-pass (EFC 2-stage, Multi Exposure 6-zone, Anti-Warp 2/3-pass, LUMEN `MULTI_SECTOR`):** deterministyczna pętla `for (pass = 0; pass < K; pass++) { dsp_stream_raw(...); SG_MX_UVON(2, pwm[pass]); sleep(t[pass]); SG_MX_UVON(1, 0); }` — **bez hakowania `P + SG_PO_EXPO` i bez ryzyka wyścigu z wygaszeniem UV przez `chitu`**. Dla `.lumen` `sgcpl.c` czyta wprost zdekodowane `LUM_CUR_RLE` / `.s0..s(K-1)` + `exp_ms`/`pwm` z `sglumen_rt.c`, eliminując zarówno czekanie na dummy-czarny burst SPI z `.lumen.goo`, jak i nadpisywanie `P + SG_PO_EXPO = 0.0f` w `lum_run_multi()`.
   - Ustawianie `P + SG_PO_FLAG = 1/0` dla spójności UI i SDCP.
5. **Faza 4 — Tilt Peel + opcjonalny Hybrydowy Z-Lift:** bezpośrednie sterowanie TMC5130/fq6630 przez `SG_T_MOVE` / `SG_T_WREG` / `SG_T_RREG` pod `SG_T_MUTEX` z pełną fizyką z `sgpeel.c` / `sgdl.c` / `sgauto.h` / `sgcurve.h` — **bez nadpisywania `T_PROFPTR` i bez podmiany `t_ops[3]`**. Równoległy (lub sekwencyjny przy hybrydowym Z-lifcie) ruch Z do pozycji startowej kolejnej warstwy.
6. **Zakończenie warstwy:** aktualizacja pól postępu w `P` i zwrot sterowania do stockowej pętli `chitu` (odświeżenie ekranu dotykowego, SDCP v3, checkpoint Power-Loss Recovery, dekodowanie warstwy `N+1`).

### 3.2 Mechanizm przejęcia i bezpieczny fallback
- **Zero patchy sekcji `.text` (`no mprotect`, `no BL patch`, `no icache flush`)!** Dzięki wynikom RE z Etapu 0 przejmujemy `STAGE1` / `STAGE2` / `STAGE3` przez **wyrównaną 32-bitową podmianę wskaźników handlerów w RAM na stercie** (`P + 0x90`, `P + 0xa0`, `P + 0xb0`) — dokładnie ten sam, sprawdzony schemat bezpieczeństwa co podmiana `t_ops[3]` w `sgtilt.c`.
- **Wielopoziomowy fallback do stocka:**
  1. **Kill-switch plikowy:** `/customer/mod/sgcpl_disable` (plus domyślny stan opt-in w WebGUI na etapie beta) — podmiana wskaźników nie następuje.
  2. **Weryfikacja sygnatur:** niezgodność choćby 1 słowa w `cpl_sig_target[]` (adresy stockowych handlerów `STAGE1`/`STAGE2`/`STAGE3` i funkcji `0x753b4`) → brak instalacji, 100% dotychczasowej ścieżki.
  3. **Fallback w runtime (`return orig_stageX(fsm, msg)`):** dla nieobsługiwanych trybów (np. wbudowany test ekspozycji stockowej, nieznany stan wznowienia po zaniku zasilania, błąd HAL) handler wykonuje natychmiastowy 1-liniowy powrót do oryginalnej funkcji `chitu`.
  4. **Wzajemne wykluczanie:** gdy `cpl_active == 1`, stare moduły (`sgtilt.c`, `sgwait.c`, `sgmx.c`, `sgzlift.c`) automatycznie wstrzymują zapisy do `T_PROFPTR`, `W_WAIT`, `SG_PO_EXPO`, `ZL_LIFTP` i działają tylko pasywnie (telemetria/logi).
  5. **Wspólna ścieżka `cleanup:` dla UV:** każde wyjście awaryjne/pauza z `sg_custom_layer_run()` zawsze wywołuje `SG_MX_UVON(1, 0)` i weryfikuje `dsp_uv_duty_now() == 0`.

### 3.3 Prymitywy i pliki w repo
- **Gotowe HAL-e (6/6 targetów w `sgaddr.h`):** `SG_Z_*`, `SG_T_*`, `SG_DSP_*`, `SG_MX_UVON`, `SG_UV_TEMP`, `SG_PPTR`, `SG_PSTATE`, `SG_PO_*`, `dsp_stream_raw()` (`sgdisp.c`).
- **Gotowa logika pure C (host-tested):** `sgauto.h`, `sgpeel.c`, `sgdl.c`, `sgcurve.h`, `sgheat_ctl.h`, `sgefcalg.h`, `sgawalg.h`, `sgmxmask.h`.
- **Nowe pliki:** `mods/src/sgtap/sgcpl_fsm.h` (czysta maszyna stanów testowana na hoście z ASan/UBSan i mockami HAL), `mods/src/sgtap/sgcpltest.c`, `mods/src/sgtap/sgcpl.c` (cienki klej HAL + trampolina).

### 3.4 Różnice między 6 targetami
| Cecha | 16K (`Rev A / B`) | 12K (`Rev A / B`) | M5U (`Rev A / B`) | Jak obsługuje `sgcpl.c` |
|---|---|---|---|---|
| Strumień SPI LCD | `SG_SPI_RAW_STREAM=0` (pakiety `0x3c`) | `SG_SPI_RAW_STREAM=1` (raw) | `SG_SPI_RAW_STREAM=1` (raw) | Schowane w `dsp_stream_raw()` |
| UV PWM | Rev A SoC / Rev B FPGA | Rev A SoC / Rev B FPGA | Rev A SoC / Rev B FPGA | Schowane w `SG_MX_UVON` + `dsp_uv_duty_now()` |
| Grzałka kuwety | `SG_HAS_HEATER=1` | `SG_HAS_HEATER=0` | `SG_HAS_HEATER=0` | Bramkowane przez `sgheat_ctl.h` |
| Tensometr | 5 Hz UART (lub 40 Hz IRQ) | 40 Hz CS1237 | 40 Hz CS1237 | Profil Z-Squish i `stale_ticks` z `SG_GAUGE_CS1237` |
| Zakres Z | `220 mm` | `220 mm` | `165 mm` | Clamp `SG_Z_MAX_MM - 2.0` |
| Adres hooka warstwy | 2 adresy w `sgaddr.h` | 2 adresy w `sgaddr.h` | 2 adresy w `sgaddr.h` | `cpl_sig_target[]` + `check_addrs.py` |

---

## 4. Etap 0 — Wyniki RE maszyny stanów `chitu` (`s4u12k_revB`, V1.5.4B)

Zweryfikowane bezpośrednio na binarium `work/s4u12k_v154B/fs/customer/resources/chitu`:

- **Obiekt FSM w pamięci sterty:** `P = *(uint32_t *)0x2e04d8` osadza `fsm_t` pod offsetem `P + 0x00` (`+0x08` = `current_state`, `+0x14` = `user_data = P`) oraz **13 zapisywalnych deskryptorów `fsm_state_t` (po 16 B)** pod `P + 0x1c .. P + 0xec`, inicjalizowanych w funkcji `0x753b4` (`0x754c0..0x75628`) wywołaniem `0xca61c(slot, parent=0, handler, name)`.
- **Układ `fsm_state_t`:** `+0x00 parent`, **`+0x04 int (*handler)(void *fsm, void *msg)`** (wyrównany, zapisywalny wskaźnik 32-bit w RAM na stercie!), `+0x08 const char *name`, `+0x0c uint8_t depth`.
- **ABI zdarzeń (`event = *(uint32_t *)msg`):** `2 = ENTER`, `3 = TICK`, `4 = EXIT`, `5 = PAUSE` (ustawia `P + 0x2fc = 1`), `6 = STOP` (wywołuje `0xca894(fsm, P + 0xdc)`).

| Offset w `P` | Stan | Offset handlera | Stock handler (`12K Rev B`) | Rola / przejścia |
|---|---|---|---|---|
| `P + 0x1c` | `IDLE` | `P + 0x20` | `0x74ffc` | Stan bezczynności |
| `P + 0x2c` | `HOME` | `P + 0x30` | `0x74d14` | Bazowanie |
| `P + 0x3c` | `CALIBRATE` | `P + 0x40` | `0x74314` | Kalibracja |
| `P + 0x4c` | `PROBE` | `P + 0x50` | `0x73f70` | Próbkowanie / wykrywanie ciał obcych |
| `P + 0x5c` | `LEVEL` | `P + 0x60` | `0x73e08` | Poziomowanie |
| `P + 0x6c` | `WAIT` | `P + 0x70` | `0x72628` | Oczekiwanie między stanami |
| `P + 0x7c` | `CHECK` | `P + 0x80` | `0x73cfc` | Kontrola przed warstwą |
| **`P + 0x8c`** | **`STAGE1`** | **`P + 0x90`** | **`0x76198`** | Start warstwy: `0x747c0` (obliczenie argumentów), zjazd Z i powrót tiltu (`SG_Z_MOVE` `0x4f104`), `axis_is_idle` (`0x50164`), ustawia `P+0x2f3=2`, `P+0x300=now_ms` → przejście do `STAGE2` (`P + 0x9c`) |
| **`P + 0x9c`** | **`STAGE2`** | **`P + 0xa0`** | **`0x770c0`** | Wait po retrakcji (`P+0x2f3==2`), wysyłka LCD (`0x7ca94` + `0x7cae4`), UV ON (`0x7b724(2, pwm)`), odliczanie ekspozycji, UV OFF (`0x7b724(1, 0)`), `save_print_state` (`0x639cc` checkpoint Power-Loss) → przejście do `STAGE3` (`P + 0xac`) |
| **`P + 0xac`** | **`STAGE3`** | **`P + 0xb0`** | **`0x730ac`** | Bezpieczeństwo UV OFF, asynchroniczne dekodowanie kolejnej warstwy (`0xde49c` na `P+0xf0`), wait light-off, tilt peel (`0x4f104`), sprawdzenie pauzy (`P+0x2fc` → `PAUSING` `P + 0xcc`), podniesienie Z + powrót tiltu (`0x4f104`), na ostatniej warstwie `0x639cc` → `STOPPING` (`P + 0xdc`), w przeciwnym razie → `STAGE1` (`P + 0x8c`) lub `WAIT` (`P + 0x6c`) |
| `P + 0xbc` | `SUSPEND` | `P + 0xc0` | `0x72c08` | Wstrzymanie |
| `P + 0xcc` | `PAUSING` | `P + 0xd0` | `0x729d0` | Pauzowanie |
| `P + 0xdc` | `STOPPING` | `P + 0xe0` | `0x72690` | Zatrzymywanie / koniec druku |

- **Zweryfikowane funkcje pomocnicze (`s4u12k_revB`):** `0xca894` (`fsm_transition`), `0x50164` (`axis_is_idle`), `0x639cc` (`save_print_state`), `0x7b69c` (`fan_ctrl`), `0x7ca94` (`lcd_cmd`), `0x7cae4` (`lcd_send_buf`), `0xde49c` (`queue_send` kolejnej warstwy).
- **Wniosek dla Etapu 2:** podmiana `STAGE1`/`STAGE2`/`STAGE3` w `P + 0x90 / 0xa0 / 0xb0` eliminuje potrzebę patchowania sekcji `.text` i daje trywialny, natychmiastowy fallback `return orig_stageX(fsm, msg)`.

---

## 5. Realistyczna kolejność etapów wdrożenia (6 targetów)

| Etap | Zakres | Target | Status / Kryterium wyjścia (Definition of Done) |
|---|---|---|---|
| **Etap 0** | RE dokładnych granic pojedynczej warstwy w `chitu` (`STAGE1`/`STAGE2`/`STAGE3`, Pause/Stop, Power-Loss checkpoint) | `s4u12k_revB` | **Gotowe** — zmapowane 13 stanów w `P+0x1c..0xec`, wskaźniki handlerów w RAM (`P+0x90/0xa0/0xb0`) i funkcje pomocnicze |
| **Etap 1** | **Punkt 1 (Lookahead `.goo` + `.lumen` 8 warstw + krok 1b)** — `sglookahead.h` + `sglayer_cc.h` + `sglookahead_rt.c` + integracja z `sglumen_rt.c`, `sgtilt.c` i `sgwait.c` (`.ctb` zachowuje 100% przezroczysty fallback do `sglayer.c` SPI; natywny parser `.ctb` w Etapie 5) | `s4u12k_revB` (kod dla 6/6) | **Wdrożony (`.goo` zweryfikowane na żywo: `chk: 7`, `mdcm2: 0.00`, `mdym: 0.000`, `mis: 0`, `ahead: 8`)**; krok 1b podpięty z auto-bezpiecznikiem (`la_mismatch_n < 3`) i licznikiem `used`; do potwierdzenia na wydruku `.lumen` |
| **Etap 2** | **Punkt 3 (Custom Print Loop v1)** — `sgcpl_fsm.h` + `sgcpltest.c` + `sgcpl.c` (`SG_HAS_CPL`, podmiana `P+0xa0/0xb0` w RAM, Wait + 1-pass & `.lumen` `MULTI_SECTOR`, opt-in `<csvdir>/CPL` domyślnie OFF, kill-switch `sgcpl_disable`) | `s4u12k_revB` | **Wdrożony v1** (`STAGE2` + szkielet `STAGE3`, `sgcpltest` ASan/UBSan + `check_addrs.py` + ARM `AA=1/0`); do testu `DRYRUN` (Pause/Stop/fallback) i dalszego przepięcia EFC/AW/MX oraz bezpośredniego Tiltu |
| **Etap 3** | **Punkt 2 (Z-Squish 40 Hz + Hybrydowy Z-Lift)** — `sgzctrl.h` + `sgzctrltest.c` + integracja w `sgcpl.c` (`STAGE1`/`STAGE3`, opt-in `<csvdir>/ZCTRL` domyślnie OFF, kill-switch `sgzctrl_disable`) | `s4u12k_revB` | **Wdrożony** (`sgzctrltest` ASan/UBSan + ARM `AA=1/0`, wymaga 40 Hz, twarde zabezpieczenia LCD/tilt/force/stale/backlash); do testu `DRYRUN` i realnego wydruku |
| **Etap 4** | **Port 6/6 targetów** (`s4u12k_revA`, `m5u_revA/B`, `s4u16k_revA/B`) + profil 5 Hz / 16K heater | Wszystkie 6 | `check_addrs.py` 100% pass, cross-build 6/6 `AA=1` bez ostrzeżeń, weryfikacja `DRYRUN` + druk |
| **Etap 5** | Rozszerzenie Lookahead o `.ctb` v4/v5 oraz porządki po starych ścieżkach (`T_PROFPTR`/`W_EXPO`) | Wszystkie 6 | Pełna spójność `.goo` / `.ctb` / `.lumen` |
