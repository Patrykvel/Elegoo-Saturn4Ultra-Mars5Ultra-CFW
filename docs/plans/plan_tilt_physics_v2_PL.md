**Language:** Polski | [English](plan_tilt_physics_v2.md)

# Full Auto Tilt Physics v2 — implementacja i plan walidacji

**Stan kodu `158eefa`** · Rdzeń wdrożony, walidacja sprzętowa w toku.
**Targety:** 6/6 (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`)  
**Powiązane dokumenty:** [`plan_full_auto_tilt.md`](plan_full_auto_tilt.md) · [`tilt_automation_audit.md`](../tilt_automation_audit.md) · [`dynamic_tilt.txt`](../dynamic_tilt.txt) · [`dynamic_wait.txt`](../dynamic_wait.txt)  
**Powiązane moduły:** `mods/src/sgtap/sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgcurve.h`, `sgtilt.c`, `sgwait.c`, `tools/analysis/log_audit.py`

**Mapa algorytmu** · [PDF](../tilt_algorithm_v2_PL.pdf) · [HTML](../tilt_algorithm_v2_PL.html)

**Fizyka warstwy** · [PDF](../tilt_physics_v2_PL.pdf) · [HTML](../tilt_physics_v2_PL.html)

> **Nawigacja:** aktualny stan kodu, mapa dokumentów i obowiązkowy protokół przed zmianą żyją w [`../tilt_physics_notes_PL.md`](../tilt_physics_notes_PL.md). Plan kolejnej iteracji (drabinka presetów, test bloomingu, poprawki DL/Stefan/`MULTI_GATE`/chatter): [`plan_tilt_physics_v2.1_PL.md`](plan_tilt_physics_v2.1_PL.md). Baza przypadków z logów: [`../tilt_log_cases_PL.md`](../tilt_log_cases_PL.md).

---

## 1. Stan wdrożenia

- [x] Etap 0. [Analizator](../../tools/analysis/log_audit.py) obsługuje raporty 2D/3D (`--html raport.html`) i symulację (`--sim --preset 1`). Historyczne siedem wydruków opisano poniżej. Zysk 65,8 min dla KorokDiorama-Base był prognozą symulatora.
- [x] Etap 1. Rdzeń C i Manual v2 są w repozytorium od `c232f13`. Full Auto dobiera parametry warstwy. Manual v2 udostępnia wybrane mechanizmy przez `MANUAL_ADV` / `manadv`, m.in. ochronę szyjki, anti-windup i kontrolę docisku. Profile żywic przechowują ustawienia Tilt i Wait.
- [ ] Etap 2. Porównać powtarzalne wydruki na 12K i 16K po ostatnich korektach. Na Mars 5 Ultra potwierdzić próg tła 180 g. Obsługa sześciu wariantów w kodzie nie przesądza o walidacji na każdej drukarce.
- [ ] Etap 3 (opcjonalny). Adaptacyjna pauza po UV pozostaje pomysłem do osobnej oceny. Dynamic Wait działa przed UV.

## 2. Wartości bazowe Full Auto poza raftem

| Preset | g/cm² | Release S1 / S2 (°/s) | Return S1 (°/s) | Return S2¹ (°/s) | DW 40 / 5 Hz (s) |
|---|---:|---:|---:|---:|---:|
| Delicate | 260 | 50 / 108 | 120 | 60 → 36 | 0.7 / 1.2 |
| Balanced | 400 | 80 / 136 | 140 | 96 → 50 | 0.5 / 1.0 |
| Fast | 540 | 100 / 144 | 144 | 120 → 56 | 0.5² / 1.0 |

¹ Od lekkiego do zwartego przekroju, przed korektami. DW oznacza długość okna. Numer 2 zachowuje zgodność z dawnym Tough. Dla raftu Balanced startuje od 30 / 90 i wraca z 100 / 30 °/s. Prędkości zadane mogą różnić się od osiągniętych.  
² `v1.5.6` używa `dw_win = 0.5 s` / `dw_min = 0.5 s` (40 Hz); [`plan_tilt_physics_v2.1_PL.md`](plan_tilt_physics_v2.1_PL.md) przywraca `0.4 s` po kalibracji progu bloomingu.

## 3. Od obrazu do następnej ekspozycji

### Release S1 · [sgauto.h](../../mods/src/sgtap/sgauto.h) + [sgdl.c](../../mods/src/sgtap/sgdl.c)

Dla prawidłowej maski i A > 0,05 cm² funkcja `sgauto_eff_peel_cm2` bierze większą z wartości pola najgęstszego pasa i A pomniejszonego o 25% nadwyżki ponad 6 cm², maksymalnie A. Po rafcie szyjka to historyczne minimum median z trzech pól ≥0,25 cm². Podgląd i duplikaty nie uczą historii. Do obliczenia stosunku r używamy mianownika co najmniej 0,4 cm².

```text
r       = A / max(neck_min, 0.4)
f_neck  = clamp(1 − 0.08 × max(r − 2, 0), 0.55, 1)
raw     = peak_min + stress × A_eff × f_neck
lim_eff = round10(clamp(raw, min(cap, max(400, peak_min + 3.5 × stress)), cap))
```

Bez historii szyjki lub na rafcie mnożnik wynosi 1. Brak obrazu uruchamia zastępcze 8,5 cm² bez redukcji. Domyślne pułapy to 8000 g dla Saturnów i 5000 g dla Marsa. Próg tła 16K / 12K / Mars wynosi odpowiednio 100 / 350 / 180 g lub 27% skalibrowanej wartości PLATE.

Po rafcie nowe pole ≥1,5 cm² ogranicza S1 do 24°/s, stan przyssania 2 do 20°/s. Przy r ≥3,5 dochodzi ograniczenie zależne od szyjki. Sama wnęka nie dowodzi przyssania. Po przekroczeniu limitu typowa korekta mnoży współczynnik prędkości przez `clamp(0.88 × lim_eff / peak, 0.45, 0.90)`. Wzrost w zwykłej pętli wynosi do 8% na krok. Przy wiarygodnym przeciążeniu spadek prędkości ≥25% i spadek obciążenia na cm² <12% aktywują dolne ograniczenie `max(22, 0.40 × S1_preset)` w granicach bieżącej bazy. To heurystyka udziału adhezji statycznej.

### Dynamic Tilt · [sgpeel.c](../../mods/src/sgtap/sgpeel.c) + [sgtilt.c](../../mods/src/sgtap/sgtilt.c)

Kąty dotyczą mimośrodu. Bez bieżących próbek siły brak zgody na przyspieszenie i wcześniejszy stop. Po rozpoznaniu separacji lub `nopeel` obowiązuje próg `vfast_gate`. W trybie wizyjnym dla wielu stref zwykle wynosi on kąt geometrii, dla samych drobnych podpór może spaść do `max(20°, 0.75 × geom_deg)`. Pojedyncza strefa ma próg 0°. Długi obiekt (A ≥2 cm², rozpiętość Y ≥0,40, ymax ≥0,75) po piku wymaga jeszcze odbicia ≥60% lub kąta ≥0,55 × geom_deg. Ponowne ciągnięcie blokuje obie decyzje.

```text
target = max(gate_deg, sep_deg + win_deg)
lead   = min(24°, 0.85 × ω² / (2 × D_eff))
trigger_min = max(target − lead, sep_deg + 3°, vfast_gate)   [lead > 0]
```

Zapas wynosi 8–28°. Przy ω <12°/s wyprzedzenie wynosi zero. Snap-off wyłącza wyprzedzenie tylko w Manual. W Full Auto zależy od obciążenia i drogi hamowania we wszystkich profilach. [Zabezpieczenia po ponownym wzroście siły](../dynamic_tilt.txt) wymagają testów sprzętowych. Wymuszony pełny skok ma 140°. Po prawidłowym skróceniu sterownik aktualizuje D_eff (40–200°/s²) z drogi od komendy do zatrzymania, z wagą nowego pomiaru 25%. Historyczne +22° nie jest stałą poprawką.

### Return · Dynamic Wait · [sgwait.c](../../mods/src/sgtap/sgwait.c)

Największa wyspa 1–5 cm² płynnie zmienia S2. Poniżej 5 mm dochodzi wpływ docisku i lepkości, poniżej 3,5 mm także pola >4 cm². Po rafcie wzrost S2 zajmuje cztery warstwy. Docisk >3500 g poza raftem mnoży S2 przez `clamp(3500 / squish_g, 0.45, 1)`. Próg przejścia na S2 wynosi 20–36°, powtarzające się wielokrotne piki mogą podnieść go do 60°. Plateau i drgania korygują Release S1.

`t_tail` szacuje czas połowicznego zaniku od +0,3 s po szczycie (próg 15 g w tej próbce). `visc_idx` pomija raft i silne przyssanie. Korekty lepkości wymagają dwóch próbek. DW sprawdza dryf i stabilność podokien, a przy niewielu próbkach wykorzystuje reszty regresji. Zwykłe progi zmiany w oknie wynoszą 2,1–3,5 / 2,5–4,0 / 3,2–5,2 g, z rezerwą do 1,5 g na szum. To wartości w gramach na okno. Maksymalny czas może zakończyć oczekiwanie bez potwierdzenia stabilizacji.

## 4. Jak weryfikować zmiany

- Porównać ten sam model, żywicę, temperaturę i profil. Rozdzielić raft, pierwsze cztery warstwy po nim i korpus. Sprawdzić `peak_g / lim_eff`, `start_ds`, `squish_g`, czas warstwy i jakość podpór. Symulator służy do porównania wariantów, nie odtwarza całej pętli C.
- Sprawdzić `tilt_reason` i rzeczywiście skrócone ruchy. Błąd celu to `stop_deg − target`, droga hamowania to `stop_deg − brake_deg` przy dodatnim `brake_deg`. Starsze logi nie zawierają tej komendy. Nie zastępować jej przez `gate_deg`. [Mapa diagnostyki](../ARCHITECTURE.md#tracing-a-layer-through-full-auto).

> Audyt poniżej opisuje wcześniejszy kod. [Sprawdź wdrożone poprawki i sposób weryfikacji wpływu temperatury](../tilt_physics_notes_PL.md).

### 4.1. Audyt v2.1 — wyniki odtworzone na hoście

Stan kodu `158eefa`, bez zmian w sterowniku. Testy syntetyczne sprawdzają obliczenia. Nie rozstrzygają, co spowodowało zmianę etykiety podczas konkretnego wydruku.

**P0 — poprawić pomiar przed zmianą wag.** Porównanie [sgauto_wait_tail_ms](../../mods/src/sgtap/sgauto.h#L375) z [analyze_wait_bins](../../tools/analysis/log_audit.py#L113). Każda liczba to g w kolejnym przedziale 100 ms od piku. Czas liczymy od +300 ms do spadku do połowy wartości z +300 ms.

| Wejście | Firmware C | Python | Oczekiwane zachowanie |
|---|---:|---:|---|
| 800, 600, 450, 300 | 0 ms | brak | Brak próbki po początku pomiaru. Nie aktualizować średniej ani licznika. |
| 800, 600, 450, 300, 280, 260, 240, 200, 170 | 500 ms | 500 ms | Po 500 ms wciąż 170 > 150 g. To jedynie dolna granica. |
| Ten sam przebieg z dopisanymi 130, 80 | 550 ms | 550 ms | Przecięcie 150 g w połowie odcinka 170 → 130 g. |
| 500, 100, 50, 30, 16, 15, 12 | 100 ms | 200 ms | Próg 15 g osiągnięty po 200 ms. W C warunek `denom > 1.0` pomija interpolację dla 1 g. |

Wprowadzić osobny stan dla niezaobserwowanego przecięcia. Zachować rozpoznanie szybkiego zaniku przy rzeczywiście niskiej sile. Gdy brakuje +500 ms, oznaczyć brak `r500` zamiast podstawiać wcześniejszą próbkę. Flaga `censored` w Pythonie dotyczy połowy piku, a nie połowy ogona. Dodać powyższe przypadki do testów C i Pythona, w tym z przesuniętym pikiem. Zweryfikować udział niepełnych pomiarów dla 5 i 40 Hz, aby odrzucanie próbek nie wykluczyło systematycznie wolnego zaniku.

**P1 — progi niezależne od etykiety.** [sgauto_compute_layer](../../mods/src/sgtap/sgauto.h#L683), Balanced, 40 Hz, warstwa 150, Z = 8 mm, pole całkowite 15 cm², po rafcie, bez innych korekt. W dwóch pierwszych próbach indeks wynosi 1,00.

| Jedyna zmiana | Wynik | Co sprawdzić |
|---|---|---|
| Największa wyspa 9,99 → 10,00 cm² | Minimum DW 0,5 → 0,8 s | Płynnie wprowadzać dodatek przed 10 cm². |
| Największa wyspa 11,99 → 12,00 cm² | Return S2 50 → 42°/s | Testować stopniowe dojście do mnożnika 0,82 przed 12 cm². |
| Indeks 1,450 → 1,451 przy wyspie 12 cm² | Okno 0,5 → 1,0 s, minimum 0,8 → 1,3 s, maksimum 45 → 60 s | Porównać z interpolacją poniżej. |

Skoki są potwierdzone. Ich wpływ na powierzchnię i czas wydruku wymaga próby. Przy testach zachować poziom ochrony po przekroczeniu progów. Nie wygładzać awaryjnych ograniczeń od przyssania.

### 4.2. Proponowane zmiany i kolejność prób

[Katalog żywic](../resin_catalog.xlsx) · [Jak dodawać materiały i pomiary](../resin_catalog.md)

1. **Dynamic Wait.** Poza raftem użyć `u = clamp((visc_idx − 1,30) / 0,15, 0, 1)`. Interpolować okno i dodatek do minimum między obecnymi wartościami dla presetu i częstotliwości. Zachować maksymalny czas jako osobny limit. Dla Balanced 40 Hz okno rośnie od 0,5 do 1,0 s w krokach 0,1 s. Przy stałym progu 2,5 g odpowiada to zmianie dopuszczalnego dryfu z 5 do 2,5 g/s. Porównać też wariant ze stałym progiem w g/s, zachować test krzywizny i dwa potwierdzenia.
2. **Phase & Signals.** [Etykieta Resin](../../mods/src/www/js/02_chart.js#L592) korzysta z klasy z histerezą, a znacznik Viscous w Full Auto z flagi spowolnienia powyżej 1,35. Rozróżnić klasę i aktywną korektę. Przetestować 2 wiarygodne warstwy do podwyższenia klasy i 4 do obniżenia wyłącznie w prezentacji. Nie opóźniać zabezpieczeń ani Auto-Heat Boost.
3. **Oddzielić przepływ od ustawień.** Dla tego samego modelu, partii i temperatury porównać 30 i 50 µm przy porównywalnych polach wysp i Z. Nominalna warstwa nie wyznacza chwilowej szczeliny. Sprawdzić wpływ narzuconego minimum, grzania i timeoutu na `wait_s`. Dopiero po poprawieniu braków danych porównać wagi ogon / r500 / czas 50/25/25 z 60/30/10 i czasem stabilizacji niezależnym od wymuszonej pauzy.
4. **Uczenie temperatury na 16K.** Łączyć rzeczywistą temperaturę zbiornika z profilem, Z ≥ 5 mm, podobną geometrią i warstwą. Wykluczyć raft, przyssanie, anomalie i brakujące pomiary. Porównać ustalone temperatury w zakresie producenta, odseparować rozgrzewanie. Nie stosować drugiego mnożnika prędkości za temperaturę, jeśli reakcja jest już widoczna w sile.
5. **Profil materiałowy.** Opcjonalne pola obejmują rodzinę, lepkość, temperaturę i metodę pomiaru, gęstość, zalecany zakres temperatury, moduł, wytrzymałość i wydłużenie wraz ze stanem utwardzenia. Zachować Auto bez danych. Osobno oceniać przepływ (Return i DW), odpowiedź podpór (Release S1, siła i drgania) oraz opóźnienie separacji (kąt, odbicie i zapas). Nie przeliczać danych po utwardzeniu na limit siły świeżej warstwy.

[Hyperfine](https://phrozen3d.com/uploads/Blogs/shopify/Aqua_Hyperfine_Series_EH_20260225.pdf) i [RPG](https://phrozen3d.com/uploads/Blogs/shopify/RPG_Series_EN_20260407.pdf) mają nakładające się zakresy lepkości 300–350 i 200–350 cP, ale wydłużenie po utwardzeniu wynosi odpowiednio 2,9–6,6% i 25,3–30,6%. W obu tabelach przy liczbie 30 brak jednostki. Do kalibracji potrzeba krzywej lepkość–temperatura tej samej formulacji z warunkami pomiaru. Light-off Delay z innej kinematyki nie wyznacza DW Saturna.

## 5. Materiały historyczne sprzed wdrożenia v2

Poniższe obserwacje opisują punkt wyjścia. Założenia fizyczne są uproszczeniami. Aktualne reguły sterownika opisano powyżej.

### 5.1 Co mówi literatura naukowa i inżynieria branżowa

1. **Jan Mrázek (`blog.honzamrazek.cz` — *mind.dump()*):**
   * **Eksperymenty z tensometrem („mit wielkiej siły odrywania”):** czysta adhezja warstwy utwardzonej do folii FEP jest stosunkowo niewielka. Największe, destrukcyjne siły (`10–20 kg`) występujące w cyklu druku pochodzą przede wszystkim z oporu lepkiego przepływu ściskanego filmu żywicy zgodnie z **prawem Stefana dla przepływu ściskającego**:
     $$F = \frac{3\pi\,\eta\,R^4}{2\,h^3}\,\frac{dh}{dt}$$
     gdzie $\eta$ to lepkość dynamiczna żywicy, $R$ — promień przekroju wyspy, $h$ — grubość szczeliny, a $\frac{dh}{dt}$ — prędkość zbliżania. Dominują człony $R^4$ oraz $1/h^3$ — największy skok ciśnienia zachodzi dopiero w ostatnich ułamkach milimetra przed dnem.
   * **Ugięcie ramy i sprężyn stołu:** w Saturn 4 Ultra i Mars 5 Ultra stół wisi na **4 sprężynach samopoziomujących**. Zbyt szybki powrót kuwety ściska te sprężyny; jeśli UV odpali zanim żywica ucieknie i sprężyny się rozprężą, pojawiają się *blooming*, stopa słonia, zawyżona grubość warstw bazowych i rozwarstwienia.
   * ***Wait Before Print* (czas osiadania przed ekspozycją):** kluczowy parametr jakościowy — u nas rozwiązany dokładniej niż statyczne szacunki pola z UVTools dzięki 40 Hz `Dynamic Wait` i nowemu wskaźnikowi *Squish Viscosity Index* (`t_tail` od `+0.3 s`).
   * ***Wait After Cure* (*dark polymerization*):** polimeryzacja rodnikowa trwa jeszcze ok. `0.5–1.5 s` po zgaśnięciu UV. Krótka pauza przed startem ruchu wzmacnia świeżą („zieloną”) warstwę, co stanowi fizyczny fundament szybkich profili druku („Vroom”).

2. **Xiangquan Wu, Qin Lian, Dichen Li & Zhongmin Jin (2017)** — *„Tilting separation analysis of bottom-up mask projection stereolithography based on cohesive zone model”* (*Journal of Materials Processing Technology*, Vol. 243, s. 184–196) oraz **Yayue Pan & Haiyang He (2017)** — *„Study of separation force in constrained surface projection stereolithography”* (*Rapid Prototyping Journal*):
   * **Model strefy kohezyjnej (CZM) dla uchylnej kuwety:** w przeciwieństwie do podnoszenia pionowego w osi Z (jednoczesne oderwanie całej powierzchni $A$), kuweta uchylna realizuje **progresywną propagację linii pękania** (jak odklejanie taśmy od jednej krawędzi).
   * **Szerokość frontu vs pole:** szczytowa siła $F_{\max}$ zależy przede wszystkim od **chwilowej szerokości frontu odrywania $W_x$**, sztywności kohezyjnej układu i lepkości, natomiast wskaźnik obciążenia $\int F\,d\theta$ rośnie z polem przekroju i odległością od zawiasu.
   * **Prędkość kątowa $\omega$:** wyższe $\omega$ zwiększa pozorną energię pękania (składowa lepkosprężysta i podciśnienie pod linią frontu), ale **nie usuwa bazowej energii pękania granicy żywica–FEP** ($F_{\text{static}}$).

3. **Formlabs** (patenty US `10,201,963`, `10,926,457`, `11,590,689` — *Systems and methods for an improved peel operation during additive fabrication*):
   * Mechanika zawiasu i dźwigni obniża pik siły poprzez zamianę równoczesnego odrywania na linię pękania.
   * **Fizyczny kompromis uchylnej kuwety:** pojawia się **niesymetryczne ścinanie boczne oraz moment gnący (*lateral shear / twist*)**, szczególnie niebezpieczne dla wysokich, smukłych obiektów wiszących na wąskich końcówkach podpór.

4. **Prusa Research — Original Prusa SL1 / SL1S SPEED** (`prusa3d/Prusa-Firmware-SL1`, FW 1.8.0+):
   * Firmware zrezygnował z zamkniętych presetów (*Fast / Slow / High Viscosity*) na rzecz **3 prostych mechanizmów fizycznych**:
     1. `Area Fill Threshold` — wybór profilu prędkości i opóźnień według pola przekroju warstwy,
     2. `Delay Before Exposure` — główny parametr dla żywic o wysokiej lepkości,
     3. `Delay After Exposure` — pauza *dark curing* przed rozpoczęciem odrywania.
   * Podkreśla również, że **samo kołysanie kuwety aktywnie miesza żywicę i przyspiesza jej napływ (*reflow*)** znacznie skuteczniej niż ruch pionowy Z — dlatego nie trzeba nadmiernie pogłębiać skoku wyłącznie w celu dopływu żywicy.

---

### 5.2 Empiryczne dane z 7 realnych wydruków (`12K` rzadka + `16K` gęsta żywica)

Pole pod krzywą siły względem kąta (g·°) służy do porównań. Obliczenie pracy w dżulach wymaga przemieszczenia w kierunku siły lub momentu i kąta w radianach.

| Wydruk | Mediana `cm²` | Mediana `peak_g` | Stress (`g/cm²`) | `peak°` | `sep°` | `stop°` | `V1` | `squish` | Czas/warstwę |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `mk16a1_body` *(12K, rzadka)* | `1.3` | `664 g` | `495` | `10.2°` | `19.4°` | `48.2°` | `70 °/s` | `0 g` | `4.0 s` |
| `auto_mode_test` *(12K, rzadka)* | `3.2` | `1398 g` | `409` | `11.6°` | `21.4°` | `53.2°` | `67 °/s` | `54 g` | `3.8 s` |
| `Island_test` *(12K, rzadka)* | `1.8` | `338 g` | `159` | `13.6°` | `42.9°` | `61.2°` | `70 °/s` | `0 g` | `4.1 s` |
| `Cones_v3` *(12K, rzadka)* | `1.9` | `1603 g` | `811` | `10.1°` | `18.5°` | `47.8°` | `70 °/s` | `0 g` | `4.0 s` |
| `suction_tower` *(12K, rzadka)* | `2.3` | `1438 g` | `543` | `9.8°` | `18.1°` | `47.7°` | `70 °/s` | `124 g` | `8.7 s` |
| `Siraya_v5` *(12K, rzadka)* | `0.5` | `1313 g` | `1828` | `11.7°` | `32.5°` | `48.0°` | `100 °/s` | `481 g` | `9.5 s` |
| `KorokDiorama-Base` *(16K, gęsta, 2,194 w.)* | `21.7` | `3733 g` | `190` | `12.2°` | `17.5°` | `71.2°` | **`10 °/s`** | `791 g` | `12.1 s` |

**Skalowanie siły z powierzchnią (3,764 warstwy z rzadkiej żywicy + `KorokDiorama`):**
* `0.3–1.0 cm²` (`n=869`): mediana `362 g` (`530 g/cm²`)
* `1.0–2.0 cm²` (`n=1,028`): mediana `609 g` (`464 g/cm²`)
* `2.0–4.0 cm²` (`n=736`): mediana `1,272 g` (`428 g/cm²`)
* `4.0–7.0 cm²` (`n=650`): mediana `1,744 g` (`342 g/cm²`)
* `7.0–11.0 cm²` (`n=481`): mediana `2,899 g` (`316 g/cm²`)
* `21.7 cm²` *(gęsta, `KorokDiorama`)*: mediana `3,733 g` (`190 g/cm²`)

**Czułość siły piku na prędkość odrywania (`auto_mode_test`, `cm² ∈ [2..5]`, `n=401`):**
* `≤ 35 °/s` (`n=80`): mediana **`414 g/cm²`**
* `36–65 °/s` (`n=60`): mediana **`389 g/cm²`**
* `> 65 °/s` (`n=261`): mediana **`483 g/cm²`**

Wniosek: **3-krotne spowolnienie zmniejsza pik siły tylko o ok. `15–20%`**, ponieważ **`~75–85%` oporu to statyczna adhezja $F_{\text{static}}$** (zależna od chemii żywicy, ekspozycji, napięcia FEP i szerokości frontu), a nie od prędkości silnika.

**Korelacje w korpusie `KorokDiorama` (`n=1,785`, bez przyssawek):**
* `peel_cm2`: $r(\text{peak\_g}) = -0.189$, $r(\text{work}) = +0.426$
* `peel_peak_band_cm2`: $r(\text{peak\_g}) = +0.131$, $r(\text{work}) = +0.241$
* `peel_max_isl_cm2`: $r(\text{peak\_g}) = -0.004$, $r(\text{work}) = -0.047$
* `peel_ymax`: $r(\text{peak\_g}) = -0.219$, **`r(work) = +0.686`**

**Odwrócenie ochrony w dawnym `Full Auto v1`:**
* `auto_mode_test` *(mały detal `3.3 cm²`)*: `lim_eff = 1,780 g` → efektywnie **`540 g/cm²`**, mediana `Release V1 = 67 °/s`, `0%` warstw uwięzionych na `≤ 12 °/s`.
* `KorokDiorama` *(masywna baza `21.8 cm²`)*: `lim_eff = 3,830 g` → efektywnie **`175 g/cm²`**, mediana `Release V1 = 10 °/s`, **`77.0%`** warstw uwięzionych na dnie prędkości.
