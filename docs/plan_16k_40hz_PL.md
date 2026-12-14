# Plan działań: Tensometr 40 Hz na Saturn 4 Ultra 16K i ujednolicenie algorytmów

## Cel projektu

Podniesienie efektywnej częstotliwości odczytu tensometru na **Saturn 4 Ultra 16K** (`s4u16k_revA` i `s4u16k_revB`) z obecnych **~5 Hz** (okres ~197 ms) do **~40 Hz** (okres ~25 ms), tak aby ujednolicić działanie algorytmów **Dynamic Tilt**, **Dynamic Lift**, **Dynamic Wait** i **wykresu Live** z drukarkami **Saturn 4 Ultra 12K** oraz **Mars 5 Ultra** (które czytają CS1237 bezpośrednio z 40 Hz).

---

## Stan obecny (fakty z RE)

Na podstawie analizy [strain_gauge_board_fw.txt](strain_gauge_board_fw.txt) oraz [strain_gauge_protocol.txt](strain_gauge_protocol.txt):

* **Architektura 16K:** zewnętrzna płytka MCU **STM32G0** (Cortex-M0+, bez RTOS) połączona przez `/dev/ttyS1` (`115200 8N1`). Na płytce jest ten sam układ ADC **CS1237** co w 12K/M5U (bit-bangowany na `PA7=SCLK`, `PA6=DOUT/DRDY`).
* **Mechanizm aktualizacji MCU:** przy **każdym uruchomieniu** `chitu` (`ymodem.c` @ `0x7ea80`) wysyła po YMODEM plik `/customer/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin` (`16 296 B`: nagłówek `0x800 B` + obraz `0x37a8 B` linkowany pod `0x08004000`). Pole `0x10..0x1f` nagłówka to zwykłe **MD5** payloadu. Bootloader (`0x08000000–0x08003fff`) po otrzymaniu bloku 1 (nagłówka) odsyła `CAN` (`0x18 0x18`), jeśli uzna firmware za aktualny.
* **Dlaczego dziś jest tylko ~5 Hz:**
  1. `ReadSample()` (`0x08004ab8`) **przed każdą próbką** wywołuje `WriteConfig(0x0C)` (`SPEED_SEL=00` → **10 Hz**, `PGA=128`, `CH=A`). Zapis konfiguracji restartuje konwersję CS1237, więc pojedyncza próbka blokuje pętlę główną na **2× DRDY ≈ 190–195 ms**.
  2. Sampler (`0x08004ae0`) ma dodatkowy limit `>= 101 ms` (`cmp r0, #0x63` @ `0x08004af2`), który ogranicza odczyt do max ~10 Hz.
  3. `chitu` dokłada ~20 ms własnego narzutu między odpowiedzią a kolejnym zapytaniem `01 03 43 2b`.

---

## Mapa działań (5 faz z bramkami bezpieczeństwa)

```mermaid
flowchart TD
    F0["Faza 0: Analiza chitu i STM32G0 (read-only)"] --> G0{"Czy chitu bezpiecznie zniesie 40 Hz?"}
    G0 -- "Wymaga korekty" --> F0B["Zaplanowanie ew. patcha pollingu / bufora chitu"]
    G0 -- "Tak" --> F1["Faza 1: Runtime 40 Hz w libsgtap.so + diagnostyka WebGUI"]
    F0B --> F1
    F1 --> F2["Faza 2: Przygotowanie patcha FW STM32G0 (0x1C + ciagly odczyt)"]
    F2 --> G1{"Test 1: Bezpieczny upgrade i powrot do stocka (1 jednostka testowa)"}
    G1 -- "Bootloader blokuje downgrade" --> STOP["STOP: Zbadac regule wersji w naglowku przed dalszymi testami"]
    G1 -- "Upgrade i powrot OK" --> F3["Faza 3: Testy na zywo (szum, kalibracja, poziomowanie, wydruk)"]
    F3 --> F4["Faza 4: Integracja opt-in w CFW i weryfikacja dla uzytkownikow"]
```

### Faza 0 — Analiza przed-wdrożeniowa (ZAKOŃCZONA — Read-Only)
Analiza statyczna plików z `work/s4u16k_v159` (`s4u16k_revA`) i `work/s4u16k_v157B` (`s4u16k_revB`) wyjaśniła kluczowe niewiadome:

1. **Identyczność binarki MCU (`Rev A == Rev B`):** plik `upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin` jest **w 100% identyczny bit-w-bit** na obu rewizjach 16K (`SHA-256: f94253937372e12c502331b7300ccc9abeb58d82dcb47618a55a82d4d1964150`). Jeden patch STM32G0 pokrywa oba targety.
2. **Stockowy handler komend UART (`0x080045a4`):** obsługuje **wyłącznie** 4-bajtową ramkę `01 03 <CRC16>` (zwrot ostatniej próbki). Wszystko inne odrzuca po 1 bajcie — w stockowej aplikacji STM32G0 **nie ma żadnych ukrytych komend debugowych ani zrzutu flasha**.
3. **Blok ustawień bootloadera (`0x08003800`) i flaga potwierdzenia startu:** przy uruchomieniu (`main` @ `0x08004536..0x08004560`) aplikacja STM32G0 czyta 32-bajtowy blok z flasha pod adresem **`0x08003800`** (ostatnia strona 2 KB obszaru bootloadera). Ma on dokładnie taki sam układ jak pierwsze 32 bajty nagłówka `.bin`:
   * Bajty `4..6` (`01 01 05`) są drukowane jako `app version:%d.%d.%d`.
   * **Bajt `8`** działa jako **flaga potwierdzenia poprawnego startu**: jeśli `byte[8] == 0`, `main()` ustawia `byte[8] = 1` i zapisuje blok z powrotem do `0x08003800` (`0x08004c2c`). To silna przesłanka, że bootloader zeruje `byte[8]` podczas flashowania i sprawdza ją przy starcie, by potwierdzić, że nowy firmware wstał.
4. **Minimalny rozmiar patcha 40 Hz:** `ReadSample()` (`0x08004ab8`) to jedynie `WriteConfig(0x0C); Read();`, a sampler (`0x08004af2`) sprawdza `cmp r0, #99` (`0x63`). Wywołanie `WriteConfig(0x1C)` raz w inicjalizacji (`0x08004ad8`), wy-NOP-owanie `bl WriteConfig` w `0x08004ab8` i zmiana `cmp r0, #99` → `#0` to bardzo mały, chirurgiczny patch.
5. **Pętla pollingu `/dev/ttyS1` w `chitu` (`0x80d50` i `0x7e7d4`) — kluczowe odkrycie czasowe:**
   * Funkcja odpytująca (`0x7e7d4`) ma dokładnie jednego wywołującego (`0x80d64`).
   * `chitu` ma na sztywno **trzy `usleep(10000)` (po 10 ms)**:
     * `0x80d50`: **10 ms** przed każdym zapytaniem,
     * `0x7ea1c`: **10 ms** po każdej poprawnej odpowiedzi,
     * `0x7e930`: **dodatkowe 10 ms**, gdy 9-bajtowa odpowiedź przyjdzie rozbita na dwa `read()` (np. `"01"` + 8 bajtów).
   * **Skutek:** `chitu` **nigdy nie zaleje UART-a i nie zatka CPU** (minimum `20 ms` pauzy na cykl). Jeśli jednak odpowiedzi nadal będą rozbite na 2 `read()`-y, łączna pauza wyniesie `30 ms` (`10 + 10 + 10 ms`), przez co `chitu` może omijać co drugi okres `25 ms` z CS1237 i spaść do **~20–30 Hz**. W razie potrzeby adresy `0x7e930` i `0x7ea1c` można łatwo spatchować w `chitu` (np. `10000 → 1000 µs`).

#### Wyeliminowanie zgadywania przez firmware diagnostyczny
* **Po stronie Linuxa (`libsgtap.so`, zero ryzyka):** dodać automatyczny rejestrator wymiany YMODEM przy starcie (pierwsze ~15 s ruchu na `/dev/ttyS1` → `/media/mmcblk0p2/sglog/ymodem_boot.log` z dokładnymi timestampami ms i zdekodowanymi bajtami `SOH`/`STX`/`ACK`/`NAK`/`CAN`). To całkowicie eliminuje zgadywanie, co dokładnie zrobił bootloader przy starcie.
* **Po stronie STM32G0 (po pierwszym udanym flashowaniu):** specjalny build diagnostyczny STM32G0 zachowujący 100% kompatybilności z `01 03` + dodatkowa komenda UART (np. `01 04 <offset>` do odczytu `0x08000000–0x08003fff` i `0x08003800`, oraz liczniki próbek/timeoutów ADC) pozwoli zrzucić cały bootloader przez `/dev/ttyS1` bez otwierania drukarki — raz na zawsze usuwając niepewność co do reguły wersji, kolejności kasowania flasha i downgrade'u.

---

### Faza 1 — Ujednolicenie `libsgtap.so` i dodanie warstwy diagnostycznej (bezpieczne do wdrożenia jako pierwsze!)
> [!IMPORTANT]
> **Kluczowa zasada architektoniczna:** Nie wiązać logiki częstotliwości z flagą kompilacji `SG_GAUGE_CS1237`! Drukarka 16K **zawsze** używa `/dev/ttyS1` (`SG_GAUGE_CS1237 = 0`), a w praktyce może pracować w trybie **5 Hz (stock)** albo **40 Hz (patched MCU)**. Wszystkie algorytmy powinny wykrywać częstotliwość **dynamicznie w runtime**.

Zmiany w C i WebGUI:
* **[sglog.c](../mods/src/sgtap/sglog.c):**
  * Ujednolicić `HIST` do `16384` dla wszystkich 6 targetów (dodatkowe ~192 KB RAM, a mieści ~6,8 min przy 40 Hz i ~54 min przy 5 Hz).
  * Rozszerzyć okno uczenia `gp_dt_us` w `sglog_on_write()` z `150000..260000 µs` na `10000..300000 µs`.
  * Dodać lekki estymator w runtime (np. okno 2 s):
    * `gauge_hz` — częstotliwość wszystkich odebranych poprawnych ramek,
    * `gauge_uniq_hz` — częstotliwość ramek, w których wartość `raw` **faktycznie się zmieniła** (krytyczne do wykrywania duplikatów z cache MCU!),
    * `gauge_dt_med_ms` / `gauge_dt_max_ms` — mediana i maksimum odstępu między ramkami,
    * `gauge_sd_g` — odchylenie standardowe szumu na biegu jałowym.
  * Dodać detekcję / licznik pojedynczych glitchy ADC (`|delta| > 200000`) również dla ścieżki UART (na wypadek zakłócenia bit-bangingu CS1237 na STM32G0), bez psucia czystych danych.
* **[sgweb.c](../mods/src/sgtap/sgweb.c):**
  * Ujednolicić `LIVE_N` do `80` dla wszystkich targetów (bufor `buf[16384]` już jest wspólny) lub wysyłać próbki z ostatnich `2 s` (max `80`).
  * Wyeksponować w `live.json` obiekt `"gauge":{"hz":...,"uhz":...,"dt_ms":...,"sd_g":...,"nrise":...,"crc_bad":...}`.
* **[sgpeel.c](../mods/src/sgtap/sgpeel.c) i [sgtilt.c](../mods/src/sgtap/sgtilt.c):**
  * Zastąpić makro `SP_DL_NRISE` w detektorze polem runtime w `struct sp_det` (np. `d->nrise = (hz >= 20.0) ? 4 : 2`), zachowując domyślny fallback dla testów hostowych (`sgpeeltest.c`).
  * Zwiększyć bufor lokalny w `sg_hist_since(&sp.pos0, raw, 16)` (z `8` na `16`).
  * **Gauge Sync (`gsync`):** gdy `hz >= 20 Hz`, automatycznie omijać opóźnienie synchronizacji fazy (przy 25 ms nie daje korzyści, a mogłoby wprowadzać zbędny jitter).
* **[sgwait.c](../mods/src/sgtap/sgwait.c):**
  * OLS `settle_grad()` jest oparte o timestamps, więc zadziała od razu przy 40 Hz, **ale** należy przetestować zachowanie `rms_rate` (wyższy szum pojedynczej próbki CS1237 przy 40 Hz — ok. 2× RMS — może lekko podnieść podłogę `rms_rate` w spoczynku).

---

### Faza 2 — Projekt patcha firmware'u STM32G0 (płytki tensometru)
Sama zmiana bajtu `0x0C -> 0x1C` i obniżenie throttle `0x63` **nie wystarczy**, aby osiągnąć prawdziwe 40 Hz!

| Wariant patcha STM32G0 | Jak działa | Szacowana szybkość | Szum RMS | Ocena |
|---|---|---:|---:|---|
| **A. Tylko `0x0C → 0x1C` + `cmp #0x63 → #0x00`** | Nadal wywołuje `WriteConfig` przed każdą próbką (restart sinc3 = 2× DRDY = ~50 ms) | ~14–18 Hz | ~0,7 g | Za wolne, marnuje połowę pasma |
| **B. `0x0C → 0x2C` (640 Hz)** | 2× DRDY przy 640 Hz (~3 ms), ale bez uśredniania w MCU | ~40–50 Hz | **~2,5–3,5 g (8×)** | Zbyt duży szum dla Dynamic Wait |
| **C. (Rekomendowany) `WriteConfig(0x1C)` raz na starcie + ciągły `Read()`** | `ReadSample()` robi tylko `Read()` (czeka na DRDY co 25 ms), `WriteConfig(0x1C)` wywoływane w `init` i tylko przy timeoutcie DRDY; throttle usunięty lub `~10 ms` | **Dokładnie 40 Hz (25 ms)** | **~0,6–0,8 g (jak 12K/M5U)** | **Optymalny — 1:1 z `cs1237.ko` na 12K/M5U** |

Dodatkowo należy stworzyć narzędzie (np. `tools/patch_gauge_fw.py`), które:
1. Weryfikuje SHA-256 stockowego `upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin`.
2. Nakłada deterministyczny patch w kodzie Cortex-M0+ (Wariant C).
3. Aktualizuje pole wersji/daty w nagłówku (wg reguły ustalonej w teście bootloadera) oraz przelicza **MD5** w bajtach `0x10..0x1f`.

---

### Faza 3 — Kontrolowany test sprzętowy (na 1 drukarce 16K z udziałem testera)

> [!CAUTION]
> **Ryzyko nieodwracalnego zablokowania płytki tensometru!** Bootloader STM32G0 (`0x08000000–0x08003fff`) jest nieznany. Pierwsze flashowanie musi odbyć się wyłącznie u świadomego testera gotowego na ryzyko (najlepiej mającego w razie czego dostęp do płytki / ST-Linka lub zapasowego modułu).

Kolejność eksperymentów (od najbezpieczniejszego):
1. **Test „No-Op” (test samej reguły bootloadera i powrotu do stocka):**
   * Zmienić 1 niegroźny bajt (np. NOP lub wersję w stringu) + przeliczyć MD5, **bez zmiany numeru wersji w nagłówku** → sprawdzić w `log1`/`log2`, czy bootloader przyjął plik (czy odrzucił `CAN`).
   * Jeśli odrzucił → podbić wersję w nagłówku (np. `1.1.5 → 1.1.6`) → sprawdzić czy przyjął.
   * **Natychmiastowy test powrotu (downgrade):** przywrócić oryginalny plik stockowy i zrobić power cycle. Sprawdzić, czy bootloader wgra z powrotem stock! *(To krytyczna bramka: jeśli downgrade nie działa po podbiciu wersji, użytkownik nie wróci do stocka zwykłym USB update — wtedy trzeba będzie mieć osobny plik „restore_5hz” z wyższą wersją!)*
2. **Test Wariantu C (40 Hz):**
   * Wgrać spatchowany plik 40 Hz, zrobić pełny **power cycle**.
   * Sprawdzić w WebGUI / logach: `hz`, `uhz` (unikalne próbki), `dt_ms`, `sd_g`, `crc_bad`.
   * Wykonać pełną sekwencję startową wydruku (dry-run bez żywicy): `calibrate` → `probe` → `level` → `foreign matter guard` (delikatny opór) → `wait` → `tilt`.
3. **Prawdziwy wydruk testowy z logowaniem:**
   * Zebrać `peel_log.csv` + CSV sesji i porównać z logami 12K (szczególnie: stabilność `Dynamic Wait` przy ~2× szumie RMS, ostrość pików peel w `Dynamic Tilt`, brak fałszywych alertów `foreign_matter_guard`).

---

### Faza 4 — Dystrybucja w CFW (bezpieczny rollout)
* **Domyślnie WYŁĄCZONE (opt-in)** w pierwszych wydaniach (np. jako przełącznik w sekcji eksperymentalnej / osobny krok aktualizacji albo dopiero po potwierdzeniu przez kilku testerów na Rev A i Rev B).
* Zachowanie oryginalnego pliku jako kopii (np. `/customer/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin.stock`) oraz jasnej ścieżki powrotu do 5 Hz.
* Aktualizacja dokumentacji: [saturn_4_ultra_16k.md](printers/saturn_4_ultra_16k.md), [strain_gauge_board_fw.txt](strain_gauge_board_fw.txt), [README.md](printers/README.md).

---

## Analiza głównych problemów i ryzyk

| # | Problem / Ryzyko | Skutek | Jak się zabezpieczyć |
|---|---|---|---|
| 1 | **Bootloader STM32G0 odrzuca downgrade** (akceptuje tylko `ver > current`) | Użytkownik po przywróceniu stockowego CFW nadal zostanie z FW 40 Hz na płytce | Przetestować najpierw zmianę samego MD5 (bez podbijania wersji); jeśli wymaga podbicia wersji, przygotować plik `stock_5hz_compat` z wyższym numerem wersji |
| 2 | **Bootloader kasuje flash przed weryfikacją MD5** | Błąd transferu lub zły nagłówek zostawia pustą aplikację (brick płytki jeśli bootloader nie zostaje w YMODEM) | Nigdy nie wysyłać niesprawdzonego pliku; zawsze weryfikować rozmiar (`16296 B`), wektor resetu i MD5 skryptem przed wdrożeniem |
| 3 | **Niezgodność taktowania `chitu` ↔ STM32G0** (np. `chitu` pyta co 20 ms = 50 Hz, ADC działa 40 Hz = 25 ms) | Co ~5. odczyt to duplikat poprzedniej wartości z cache; zaburza `reb_hold` i sztucznie zaniża zmienność | Mierzyć osobno `Frame Hz` i `Unique Hz`; w `sgpeel.c` / `sglog.c` ignorować identyczne duplikaty lub opierać `nrise` o czas / unikalne próbki |
| 4 | **Za szybki polling `chitu`** (brak `usleep` po odpowiedzi) | Setki zapytań/s, wzrost CPU, przepełnienie `hist[]` | Obowiązkowy audit pętli `/dev/ttyS1` w `chitu` (Faza 0) przed dotykaniem MCU |
| 5 | **Wyższy szum CS1237 przy 40 Hz** (~0,6–0,8 g vs ~0,3–0,4 g przy 10 Hz) | `rms_rate` w `Dynamic Wait` wzrośnie ~2×; bardzo ciasny `GRAD` (np. `1.0–1.5 g`) może wydłużać czekanie | Sprawdzić `settle_grad()` na realnych logach 16K 40 Hz; ewentualnie zweryfikować domyślne `GRAD` (`2.5 g` powinno spokojnie wystarczyć) |
| 6 | **Założenia `chitu` oparte o liczbę próbek** (np. kalibracja / leveling) | Za krótka kalibracja lub zbyt czuły `probe` / `foreign_matter_guard` | Sprawdzić w Faza 0 i zweryfikować w dry-runie (Faza 3) |
| 7 | **Różnice Rev A vs Rev B na 16K** | Inna wersja płytki tensometru lub inne zachowanie UART | Zweryfikować sumy kontrolne binarki MCU na obu targetach (`s4u16k_revA`, `s4u16k_revB`) |

---

## Jak użytkownik / tester sprawdzi, czy tensometr przeszedł na 40 Hz?

Aby osoba instalująca CFW **nie musiała używać telnetu ani ręcznie parsować logów**, warto wdrożyć 3 poziomy weryfikacji:

### 1. Live Status w WebGUI (natychmiastowy podgląd)
W zakładce **System → Diagnostics & Services** (oraz dyskretny wskaźnik w stopce wykresu Force):
* **Badge trybu próbkowania:**
  * 🟢 `Gauge: 40 Hz (25.1 ms)` — gdy `hz >= 25` i `uhz >= 25` i `crc_bad == 0`
  * 🟡 `Gauge: 5 Hz Stock (197 ms)` — gdy `hz < 10` (płytka nadal na stockowym FW)
  * 🔴 `Gauge: Cache Dup / Unstable` — gdy `hz >= 25`, ale `uhz < 15` (fałszywe 40 Hz — `chitu` pyta szybko, ale ADC nadal sampluje wolno!) lub rosną `crc_bad`
* Wyświetlane na żywo: `Poll Hz`, `Unique Hz`, `Noise SD (g)`, `CRC err`, `NRISE (active)`.

### 2. Przycisk „Test Gauge (5 s)” z raportem do skopiowania (1-klik)
W **System → Diagnostics & Services** przycisk uruchamiający 5-sekundowy pomiar z bieżących danych `live.json` (plus odczyt ostatnich linii YMODEM z `log1`/`log2` przez `sgwebd.tcl`), generujący gotową ramkę tekstową do wklejenia w zgłoszeniu:

```text
=== Strain Gauge 40 Hz Diagnostic ===
Target:       s4u16k_revA (CFW V1.36)
YMODEM boot:  OK (flashed 16/16 blocks) / CAN (up to date)
Poll rate:    40.2 Hz (dt med: 24.9 ms, p90: 25.4 ms, max: 31.2 ms)
Unique rate:  39.8 Hz (duplicates: 1.0%)
Idle noise:   0.64 g RMS (k=100.33)
CRC errors:   0
Peel NRISE:   4 samples (~100 ms, unified 40 Hz mode)
Verdict:      PASS — 40 Hz active
```

### 3. Prosty „Tap Test” na wykresie + zapis w metadanych CSV
* **Wizualnie:** użytkownik lekko stuka palcem w stolik i klika `Pause` na wykresie Live — przy 40 Hz punkty są co `25 ms` (płynna krzywa uderzenia), a przy 5 Hz co `200 ms` (grube schodki).
* **W logach wydruku:** zapisywać `gauge_hz`, `gauge_uhz`, `nrise` w pliku `.txt` każdego wydruku oraz 1 linię podsumowania w logu startowym `sgtap`, co ułatwi zdalną analizę logów od innych użytkowników.

---

## Sugerowany pierwszy krok

Najrozsądniej zacząć od **Fazy 0** (czyste, bezpieczne RE bez dotykania żadnej drukarki): sprawdzić w `work/s4u16k_v159` i `work/s4u16k_v157B` identyczność pliku `upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin` oraz zdisassemblować pętlę pollingu `/dev/ttyS1` w `chitu`. To w 100% pokaże, czy po stronie `chitu` wystarczy sama zmiana na płytce STM32G0, czy potrzebny będzie też mikro-patch opóźnienia pollingu.
