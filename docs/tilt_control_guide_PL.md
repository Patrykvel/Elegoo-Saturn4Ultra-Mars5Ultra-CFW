# Jak działają inteligentne algorytmy drukarki (przewodnik)

Ten przewodnik tłumaczy prostym językiem, jak współpracują ze sobą wszystkie automatyczne systemy sterowania i ochrony wydruku w CFW:

- **Wzrok — Layer Vision** ([sglayer.c](../mods/src/sgtap/sglayer.c), [sglayer_cc.h](../mods/src/sgtap/sglayer_cc.h)) — drukarka w locie podgląda obraz warstwy wysyłany na ekran LCD i widzi, co dokładnie będzie utwardzać: łączną powierzchnię, rozmiar największej pojedynczej wyspy, położenie względem zawiasu oraz zamknięte puste wnęki (potencjalne przyssawki).
- **Czucie — Tensometr 40 Hz / 5 Hz** ([sglog.c](../mods/src/sgtap/sglog.c), [sgwait.c](../mods/src/sgtap/sgwait.c)) — czujnik siły na bieżąco mierzy, jak mocno żywica stawia opór przy zjeździe stołu (*squish*) oraz jak mocno warstwa trzyma się folii FEP podczas odrywania (*peel*).
- **Dynamic Wait** ([sgwait.c](../mods/src/sgtap/sgwait.c)) — czeka przed naświetleniem dokładnie tyle, ile potrzeba, aż żywica wypłynie spod modelu i siła się ustabilizuje.
- **Dynamic Lift i Auto-Slow** ([sgdl.c](../mods/src/sgtap/sgdl.c)) — dobiera bezpieczną prędkość startową odrywania i zwalnia zawczasu przed nagłym skokiem przekroju lub przyssawką, a po oderwaniu przyspiesza (`vfast`).
- **Dynamic Tilt i Geometry Gate** ([sgpeel.c](../mods/src/sgtap/sgpeel.c), [sgtilt.c](../mods/src/sgtap/sgtilt.c)) — wykrywa dokładny moment puszczenia folii FEP i zatrzymuje przechył wanny wcześniej, oszczędzając czas bez ryzyka niedoklejenia z tyłu stołu.
- **Suction Cup Protection** ([sgpeel.c](../mods/src/sgtap/sgpeel.c), [sgdl.c](../mods/src/sgtap/sgdl.c), [sgwait.c](../mods/src/sgtap/sgwait.c)) — odróżnia odpowietrzone puste modele od prawdziwych przyssawek i automatycznie zwalnia odryw oraz informuje użytkownika popupem.
- **Failed Print Guard & Vat Debris Guard** ([sgpeel.c](../mods/src/sgtap/sgpeel.c), [sgvat.c](../mods/src/sgtap/sgvat.c), [sgwebd.tcl](../mods/customer/mod/sgwebd.tcl)) — wykrywa odklejenie wydruku (popup, opcjonalny buzzer i bezprzeglądarkowa Auto-Pauza) oraz chroni ekran LCD przed odłamkami na FEP i niezablokowanym stołem.

---

## 1. Wielki obrazek — kto z kim rozmawia

```mermaid
flowchart TD
    SPI["Obraz warstwy z LCD (sglayer.c)<br/>pole cm2, największa wyspa, położenie, wnęki"] --> GEOM["Geometria bieżącej warstwy"]
    SG["Tensometr (40 Hz 12K/M5U · 5 Hz 16K)"] --> WAIT["Dynamic Wait (sgwait.c)<br/>osiadanie żywicy, squish_g, squish_hold_g"]
    SG --> DET["Wspólny Detektor Odrywu (sgpeel.c)<br/>działa co 4 ms (250 Hz)"]
    CAL["Waga stołu (PLATE) + zero w powietrzu"] --> DET

    GEOM --> WAIT
    GEOM --> DL["Dynamic Lift + Auto-Slow (sgdl.c)<br/>prędkość startowa odrywu"]
    GEOM --> GATE["Geometry Gate (sgpeel.c)<br/>ochrona tylnego zawiasu"]
    GATE --> DET

    DL -->|bezpieczny start| MOT["Silnik wanny (TMC5130)"]
    DET -->|puściło: przyspiesz vfast| MOT
    DET -->|osiągnięty cel: miękkie hamowanie| MOT

    DET -->|pik sprzed vfast| DL
    DET --> SUC["Klasyfikator Przyssawek<br/>(0 brak · 1 odpowietrzona · 2 przyssawka)"]
    WAIT -->|squish + czas czekania| SUC
    SUC -->|limit <=20°/s + szersza bramka| DL
    SUC -->|bursztynowy popup raz na druk| UI["WebGUI / Alerty / Buzzer"]

    DET --> FAIL["Failed Print Guard (C)<br/>5 reguł + veto squish/przyssawki"]
    WAIT -->|squish_hold_g po +0.5 s| FAIL
    SUC -->|veto przyssawki| FAIL
    FAIL -->|Alert / Buzzer| UI
    FAIL -->|opcjonalna Auto-Pauza SDCP| PAUSE["sgwebd.tcl -> natywna Pauza drukarki"]
```

**Najważniejsza zasada:** Dynamic Lift i Dynamic Tilt **korzystają z jednego wspólnego detektora oderwania** (`sgpeel.c`, sprawdzanego co 4 ms). Dzięki temu prędkość, przyspieszenie po puszczeniu folii i skrócenie kąta wanny nigdy ze sobą nie walczą.

---

## 2. Co dzieje się podczas jednej warstwy — krok po kroku

```mermaid
sequenceDiagram
    participant C as Drukarka (chitu)
    participant L as Layer Vision (LCD)
    participant W as Dynamic Wait
    participant T as Dynamic Lift / Tilt
    participant G as Ochrona (Suction / Detach)

    Note over C,W: 1. Stół wraca na dół nad folię FEP
    W->>W: Mierzy opór wypychanej żywicy (squish_g) i podtrzymanie po +0.5 s (squish_hold_g)
    W->>C: Zwalnia czekanie, gdy siła przestaje opadać (żywica osiadła)

    Note over C,L: 2. Naświetlanie UV warstwy N
    C->>L: Wysyła obraz warstwy na ekran LCD
    L->>T: Zapisuje pole, największą wyspę, położenie przy zawiasie i zamknięte wnęki

    Note over C,T: 3. Start przechyłu wanny (0 -> 140°)
    T->>T: Wylicza próg odrywu (waga stołu + aktualna wyporność w żywicy)
    T->>T: Sprawdza Auto-Slow / przyssawkę / zmianę prędkości N->N+1
    T->>C: Rusza płynnie z wyliczoną prędkością startową

    Note over T: 4. Odrywanie (co 4 ms w trakcie ruchu)
    T->>T: Wykrywa pik siły i odbicie po puszczeniu folii FEP (lub brak peelu)
    T->>C: Przyspiesza (vfast), gdy warstwa puści i minie bramkę zawiasu
    T->>C: Miękko hamuje wannę przed 140° (Dynamic Tilt), jeśli nic już nie ciągnie

    Note over T,G: 5. Podsumowanie warstwy (po odrywie)
    T->>T: Uczy się prędkości na kolejną warstwę (wyłącznie z piku sprzed vfast)
    G->>G: Sprawdza, czy wnęka to prawdziwa przyssawka (2 warstwy z rzędu)
    G->>G: Sprawdza 5 reguł odklejenia wydruku (Alert lub Auto-Pauza)
```

---

## 3. Jak działają poszczególne systemy (po ludzku)

### A. Dlaczego drukarka waży stół i mierzy wyporność (`peak_min`)

Gdy stół jest głęboko zanurzony w żywicy na początku wydruku, żywica wypycha go w górę o ok. `150–200 g`. W chwili, gdy wanna zaczyna się odchylać, stół traci tę wyporność i tensometr widzi spadek o `-150..-200 g` — **nawet jeśli na stole nic nie jest przyklejone**.

Dlatego próg, powyżej którego uznajemy „prawdziwe oderwanie od FEP”, zmienia się dynamicznie:
1. Z wagi suchego stołu (`PLATE` z kreatora kalibracji) bierzemy bazę: **`27%` masy stołu** (np. dla stołu `1190 g` na 12K to **`321 g`**; bez kalibracji: `350 g` na 12K, `180 g` na Mars 5 Ultra, `100 g` na 16K).
2. Dopóki stół jest zanurzony w żywicy, dokładamy aktualną wyporność (do `+75%` bazy), mierzoną zawsze względem zera z powietrza (nigdy względem tary pod żywicą).
3. Gdy wydruk urośnie i stół wynurzy się ponad lustro żywicy, próg płynnie wraca do samej bazy.

---

### B. Dlaczego liczy się „największa wyspa”, a nie tylko łączne pole

Wyobraź sobie dwie warstwy o tym samym polu `5 cm²`:
- **Las 60 cienkich podpór** — żywica ucieka między nimi w ułamku sekundy, a folia FEP odrywa się bez wysiłku.
- **Jeden lity krążek `5 cm²`** — żywica musi wypłynąć spod całej średnicy (opór rośnie z czwartą potęgą promienia $R^4$!), a odryw stawia duży opór.

Dlatego `sglayer.c` nie patrzy już na samo `cm²`, tylko wylicza **spójne wyspy** (`max_isl_cm2`, `isl_cnt`):
- **Dynamic Wait** wydłuża ostrożne osiadanie tylko przy skoku dużej litej wyspy, a nie na lesie podpór.
- **Auto-Slow** zwalnia odryw tylko wtedy, gdy nagle pojawia się lita wyspa (`≥ 2 cm²`) o dużym przyroście pola (`+5 cm²` i `> 1.8×`), ignorując przyrost samych podpór.
- **Failed Print Guard** traktuje warstwę jako „litą” dopiero przy `cm2 ≥ 1.5` i `max_isl_cm2 ≥ 1.2` (albo `cm2 ≥ 6.0`), więc podpory nigdy nie wywołują fałszywych alarmów braku peelu.

---

### C. Ochrona zawiasu (Geometry Gate) i skracanie ruchu (Dynamic Tilt)

Wanna odchyla się na zawiasie z tyłu ekranu — ten sam kąt przechyłu podnosi folię **ponad 3× mniej przy tylnej krawędzi niż z przodu**.

1. **Geometry Gate (domyślnie włączony):**
   - **Jeden obiekt (`zones = 1`):** drukarka nie blokuje przyspieszenia `vfast` po prawdziwym oderwaniu (nic nie spowalnia), ale dla cienkich podpór przy tylnym zawiasie nie pozwala na przedwczesne uznanie „braku peelu” przy `20°`.
   - **Wiele obiektów z przodu i z tyłu (`zones ≥ 2`):** wcześniejsze oderwanie przedniej figurki **nie** przyspieszy ani nie zatrzyma wanny, dopóki kąt nie osiągnie bezpiecznego minimum dla tylnej figurki (`geom_deg`).
2. **Wykrywanie puszczenia folii (`sep` / `nopeel`) i wtórnego odrywu (`sec_pull`):**
   - Warstwa „puściła”, gdy siła przekroczyła `peak_min`, a potem wyraźnie **odbiła w górę** (domyślnie o `≥ 35%`, utrzymane przez `4` próbki przy 40 Hz ≈ 100 ms).
   - Jeśli po pierwszym oderwaniu (np. przedniego obiektu) nagle zacznie ciągnąć drugi obiekt (`> 150 g` głębiej), uruchamia się **`sec_pull`** — natychmiast blokuje hamowanie i `Snap-off`, dopóki drugi obiekt też czysto nie puści.
3. **Skracanie kąta wanny:**
   - Zamiast zawsze jechać do pełnych `140°`, wanna miękko hamuje po osiągnięciu `max(gate_deg, sep_deg + follow_deg)` (plus ok. `2.5–3°` miękkiego wybiegu).
   - Jeśli do zatrzymania zostało już mniej niż `45°`, przyspieszenie `vfast` jest ograniczane (do `50 °/s`) lub pomijane, żeby nie szarpać wanny tuż przed hamowaniem.
   - Opcjonalny **`Snap-off burst`** (wyłączony domyślnie) potrafi dać krótki zryw na `12°` przed zatrzymaniem, by czysto zerwać resztkę błonki żywicy.
   - Na warstwach bazowych (`1..N`) oraz na ręcznej liście *Slow Layers* skracanie jest wyłączone (zawsze pełne `140°`).

---

### D. Dynamic Lift — automatyczna prędkość odrywania

Dynamic Lift pilnuje, by siła odrywania nie przekroczyła wybranego przez Ciebie limitu (np. `2000–3000 g`), bez piłokształtnego skakania prędkości:

| Co się dzieje na warstwie | Reakcja Dynamic Lift |
|---|---|
| **Siła powyżej limitu (`> 100%`)** | Natychmiast zwalnia na kolejną warstwę w jednym kroku (proporcjonalnie do przekroczenia). |
| **Siła w „złotym pasmie” (`75–100%` limitu)** | Trzyma idealnie stałą prędkość (zero oscylacji). |
| **Siła lekka (`< 75%` limitu, realny peel)** | Delikatnie przyspiesza o **`+6%` na warstwę** aż do Twojej prędkości bazowej. |
| **Same cienkie podpory (`nopeel`)** | Rozpędza się maksymalnie do **`35%`** prędkości, żeby nie uderzyć z pełną prędkością w niespodziewaną pierwszą warstwę bryły. |
| **Nagły skok z podpór na litą bryłę (*Auto-Slow*)** | Zawczasu schodzi na 1–3 warstwy do `≤ 20 °/s`. Jeśli jednak siła okaże się lekka (`< 55%` limitu), **od razu wraca do pełnej prędkości** (*early-exit*). |
| **Przejście z warstw bazowych na normalne (`N → N+1`)** | Robi 1 warstwę próbną (*soft-handoff*) z poprzednią fizyczną prędkością — jeśli jest lekko, od razu przyspiesza. |

> **Ważne:** Dynamic Lift uczy się wyłącznie z piku siły **sprzed przyspieszenia `vfast`** (`pre_vfast_min_g`), więc opór żywicy na szybkiej końcówce ruchu nigdy nie fałszuje regulatora.

---

### E. Wykrywanie i ochrona przed przyssawkami (Suction Cup Protection)

Puste (wydrążone) modele często tworzą na ekranie LCD zamknięty pierścień z czarnym środkiem — ale **nie każdy pierścień jest przyssawką**! Jeśli model ma dobrze umieszczony otwór odpowietrzający, żywica i powietrze swobodnie uciekają.

Dlatego CFW używa **hybrydowego detektora (obraz LCD + tensometr)**:

1. **Krok 1 — Obraz LCD (`sglayer_cc.h`):** wykrywa zamknięte czarne wnęki nie dotykające krawędzi ekranu (`≥ 0.5 cm²` pojedyncza albo `≥ 0.8 cm²` łącznie).
2. **Krok 2 — Weryfikacja fizyczna na tensometrze:**
   - **Odpowietrzony kielich (`state = 1`, brak spowalniania):** jeśli przy powrocie stołu opór ściskania jest mały (`< 80 g/cm²`) i żywica szybko osiada (`< 1.8 s`), algorytm nakłada **veto odpowietrzenia** — model drukuje się z pełną prędkością!
   - **Potwierdzona przyssawka (`state = 2`):** jeśli przez **2 kolejne warstwy** wnęce towarzyszy wyraźnie podwyższony stres odrywu (`≥ 1.65×` własnej bazy wydruku) **albo** wysoki opór ściskania żywicy + długie czekanie (`≥ 2.5 s` lub dobicie do *Max Wait*), drukarka potwierdza prawdziwą przyssawkę.
3. **Co robi drukarka po potwierdzeniu przyssawki:**
   - **Dynamic Lift:** ogranicza prędkość startową odrywu do **`≤ 20 °/s`** (dopóki wnęka nie zniknie). *(Przy zupełnie nowej dużej wnęce `≥ 1.5 cm²` robi też 1 delikatną warstwę próbną).*
   - **Geometry Gate:** automatycznie poszerza bezpieczny kąt hamowania wanny o pole wnęki.
   - **Dynamic Wait:** pilnuje dokładniejszego osiadania żywicy przed UV.
   - **Powiadomienie użytkownika:** raz na wydruk wyświetla cichy (bez buzzera) **bursztynowy popup `⚠ Suction Cup Detected`** z rozmiarem wnęki, zmierzonym stresem/squishem, wyjaśnieniem *„Why:”* oraz informacją, czy ochrona aktywnie spowalnia odryw (z przyciskiem szybkiego przejścia do Telemetry Studio).

---

### F. Wykrywanie odklejenia wydruku (Failed Print Guard — Alert i Auto-Pauza)

Działa **bezpośrednio w C na drukarce** — nie wymaga otwartej przeglądarki. W *Overview → Features → Safety → Failed Print Guard* wybierasz tryb:
- **Off** — tylko baner w Telemetry Studio po fakcie.
- **Alert *(domyślny)*** — natychmiastowy popup w WebGUI + zapis w alertach + opcjonalny krótki sygnał buzzera.
- **Auto-Pause** — dodatkowo automatycznie pauzuje drukarkę natywną komendą SDCP (`Cmd: 129`), kończy bieżącą warstwę, gasi UV i bezpiecznie unosi stół (maksymalnie **1 raz na wydruk**, więc kliknięcie *Resume* nigdy nie wywoła pętli pauzowania).

#### 5 niezależnych reguł wykrywania:

| Reguła | Co wykrywa po ludzku | Alert | Auto-Pauza |
|---|---|---|---|
| **1. `nopeel`** | Warstwa jest lita (`≥ 1.5 cm²`, wyspa `≥ 1.2 cm²`), a tensometr nie czuje żadnego odrywu powyżej wyporności. | 3 kolejne warstwy | 5 kolejnych |
| **2. `zeroDrop`** | **Małe lub puste modele** (`≥ 0.20 cm²`, np. wydrążony stożek na 4 podporach): wcześniej był normalny peel (`≥ 60 g`), a nagle siła spadła praktycznie do zera (`< 15 g` i `< 10%` bazy) bez podtrzymanego ściskania. | 3 kolejne warstwy | 5 kolejnych |
| **3. `lowStress`** | Siła odrywu na cm² spadła bardzo nisko (`< 75 g/cm²`) — wyłapuje np. masowe odklejenie większości obiektów na stole (gdy odpadnie ~75–85% pola). **Wyłączona**, gdy Dynamic Lift aktywnie hamuje prędkość (`dl_f < 0.90`) albo gdy siła wciąż przekracza `2200 g` (duże zdrowe podstawy). | 5 kolejnych warstw | 6 kolejnych |
| **4. `earlyReb`** | Odryw kończy się o `≥ 18°` za wcześnie przy wysokim odbiciu (`≥ 65%`), sile „gołego stołu” (`< 1.85× peak_min`) i niskim stresie (`< 190 g/cm²`). | 4 kolejne warstwy | 5 kolejnych |
| **5. `early`** | Seria zbyt wczesnych oderwań (`< 22°` i `< 45%` kąta geometrycznego) przy sile „gołego stołu” i `< 190 g/cm²`. | 4 z 6 warstw | 5 z 6 warstw |

#### Podwójna ochrona przed fałszywą Auto-Pauzą:
- **Veto hydrauliczne (`squish_hold_g`):** po zjeździe stołu drukarka sprawdza, czy opór ściskania żywicy **utrzymuje się jeszcze `+0.45..0.75 s` po szczycie** (`≥ 150 g` i `≥ 35 g/cm²`). Krótki chlust gołego stołu przy dnie kuwety znika w `< 0.25 s` (więc nie blokuje pauzy), natomiast prawdziwy obiekt przyklejony do stołu wypycha żywicę dłużej i blokuje fałszywą pauzę niezależnie od ustawień *Min wait* czy *Dynamic Wait*.
- **Veto przyssawki (`suction == 2`):** aktywna przyssawka potrafi zmienić kąt odrywu, więc blokuje reguły kątowe i Auto-Pauzę.
- **Przejrzysty popup:** gdy pojawi się alarm lub Auto-Pauza, okno pokazuje dokładnie **dlaczego zadziałało** (zmierzona siła/stres vs baza wydruku lub próg wyporności) oraz przyciski *Inspect Telemetry* i *Pause / Resume*.

> **Uczciwie o granicach fizyki:** jeden tensometr mierzy sumę siły dla całego stołu. Całkowite odklejenie pojedynczego modelu (nawet małego `0.38 cm²`) albo utrata większości pola (`~75–85%`) jest wykrywana pewnie w kilka warstw. Jeśli natomiast na stole stoi np. 5–10 figurek i odpadnie tylko jedna mała (10–30% pola), albo gdy nawis lekko wisi na jednej krawędzi i sam się dosztywni — sumaryczny sygnał mieści się w naturalnych wahaniach druku i nie przerywa pracy.

---

### G. Ochrona kuwety przed startem (Vat Debris Guard)

Przed pierwszą warstwą drukarka zna z poprzednich wydruków dokładną wysokość dna kuwety (`Z_base`). Jeśli podczas zjazdu stołu w dół (faza *probe*, *pre-heat* lub *level*) tensometr wykryje niespodziewany opór wyżej niż dno:
- natychmiast zatrzymuje oś Z (`Z_STOP`) i **unosi stół w górę** do bezpiecznej pozycji,
- wyświetla czytelny alert z wysokością Z i siłą kontaktu — przy uderzeniu powyżej `Z = 20 mm` przypomina też o sprawdzeniu **dźwigni blokady stołu na ramieniu** (*check plate lock & vat!*), a przy samym dnie o sprawdzeniu folii FEP pod kątem odłamków.

---

## 4. Kolejność pierwszeństwa (co ma priorytet)

| Sytuacja / warstwa | Tilt Speeds | Dynamic Lift | Dynamic Tilt |
|---|---|---|---|
| **1. Slow Layers** (warstwa na ręcznej liście) | Prędkości `SLOWTILT` | Wyłączone | Wyłączone (pełne `140°`) |
| **2. Warstwy bazowe (`1..N`)** | Blok 1 (`L <= N`) | Aktywne (start od `10 °/s`) | Wyłączone (pełne `140°`) |
| **3. Warstwy normalne (`> N`)** | Blok 2 (`L > N`) | Aktywne + Auto-Slow + Suction Cap | Aktywne (skraca kąt) |

> `Layer switch N` jest zsynchronizowany dwukierunkowo między *Tilt Speeds* a *Dynamic Tilt*.

---

## 5. Ściągawka do czytania `peel_log.csv` (i Telemetry Studio)

| Kolumna | Co oznacza | Jak to interpretować |
|---|---|---|
| `kind` | `sep` (realny peel), `nopeel` (poniżej progu), `none` (brak potwierdzenia do 140°) | `nopeel` na podporach jest normalne; seria `nopeel` na litych warstwach oznacza odklejenie. |
| `peak_g`, `peak_deg` | Największa siła odrywu (g) i kąt wanny, przy którym wystąpiła | Porównuj z `cfg_pmin` i limitem Dynamic Lift. |
| `sep_deg`, `stop_deg` | Kąt potwierdzenia oderwania oraz końcowy kąt zatrzymania wanny | Różnica `sep_deg - peak_deg` (*FEP Stretch*) pokazuje, jak mocno ugina się folia lub miękki nawis. |
| `geom_deg`, `gate_deg` | Kąt wyliczony z geometrii oraz aktywna dolna bramka hamowania | Dla wielu stref lub przyssawki `gate_deg` chroni tylny zawias. |
| `reb_end` | Procent odbicia siły od piku (`%`) | Zwykle `40–95%` przy czystym strzale z FEP; spadek przy długim `sep - peak_deg` wskazuje na miękki/wiszący płat. |
| `cfg_pmin` | Aktywny próg `peak_min` na tej warstwie (z wypornością) | Wyższy na niskim Z (zanurzona płyta), po wynurzeniu równy `0.27 × PLATE`. |
| `start_ds` | Prędkość startowa odrywu (`°/s`) wybrana przez Dynamic Lift | Przy aktywnej przyssawce lub Auto-Slow spada do `≤ 20 °/s`. |
| `cm2`, `max_isl_cm2`, `isl_cnt` | Łączne pole, pole największej pojedynczej wyspy i liczba wysp | Odróżnia las podpór (`max_isl < 0.5 cm²`) od litej bryły. |
| `max_cav_cm2`, `cav_cnt`, `suction` | Zamknięte wnęki (`cm²`), ich liczba oraz stan przyssawki (`0` brak, `1` odpowietrzona, `2` przyssawka) | `suction = 1` = bezpieczna odpowietrzona wnęka; `suction = 2` = potwierdzona przyssawka. |
| `squish_g` | Szczytowy opór wypychanej żywicy przy powrocie stołu (g) | Śledzi rzeczywistą powierzchnię przyklejoną do stołu i rośnie mocno przy przyssawkach lub zimnej żywicy. |
| `det_st` | Stan Failed Print Guard (`0` OK, `1` Alert, `2` Auto-Paused, `3` Ignored) | Zaznacza dokładną warstwę wykrycia odklejenia i ewentualnej Auto-Pauzy. |
