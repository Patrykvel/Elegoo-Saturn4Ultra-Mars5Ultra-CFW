**Język:** [English *(primary)*](plan_tilt_physics_v2.3.md) · Polski

# Tilt Physics v2.3 & Closed-Loop v2 · Plan prac

> **Baza:** `v1.5.7` + Tilt Physics v2.2 (lepkość niezależna od geometrii, hamowanie `RAMPMODE=1` na 16K, wybudzanie 40 Hz event-driven, Custom Print Loop `STAGE2` + 8-warstwowy Lookahead 2.5D, telemetria czasu warstwy `wait_ms/expo_ms/peel_ms/ret_ms`).
> **Powiązane dokumenty:** [Centrum wiedzy Tilt](../tilt_physics_notes_PL.md) · [Plan v2.2](plan_tilt_physics_v2.2_PL.md) · [Custom Print Loop](../custom_print_loop_PL.md) · [Baza przypadków](../tilt_log_cases_PL.md).
> **Status:** Planowanie (jeszcze niezaimplementowane w kodzie).

---

## 1. Motywacja i wnioski z audytu v2.2

Audyt kodu v2.2 oraz realne wydruki na 12K/16K/M5U potwierdziły stabilność rdzenia Tilt Physics i `CPL STAGE2`, jednocześnie wskazując sześć konkretnych wąskich gardeł fizycznych i czasowych:

1. **Anizotropia 1D `chord_mm` (tylko oś X):** `sglayer.c` / `sglookahead.h` liczą cięciwę wyłącznie po liniach skanowania X. Obrót cienkiej ścianki `100 × 5 mm` (`5 cm²`) o 90° zmienia `chord_mm` z `5 mm` na `100 mm`, podnosząc `d_eff = min(chord_mm, sqrt(100 * max_isl))` z `5,0 mm` do `22,4 mm` (`t_ref` +57%, obejście bramki małych wysp i zaniżenie `visc_idx` o ~30%).
2. **Niewykorzystane sygnały Lookahead 2.5D:** `sglookahead.h` wylicza już `SGLA_F_OVERHANG_AHEAD`, `SGLA_F_AREA_JUMP_AHEAD`, `next_new_area_cm2` i `next_max_isl_cm2`, ale `sgauto.h`, `sgdl.c` i `sgwait.c` korzystają dotąd tylko z `la_raft_exit` i `SGLA_F_NECK_AHEAD`.
3. **Narzut `+4,5 s/warstwę` w Z-Control (`Z-Squish` / `Hybrid Z-Lift`):** pełna serializacja powrotu Tiltu i zjazdu Z (`SG_Z_STOP(0)` na `STAGE1 ENTER`), obowiązkowy stop-and-go na `z_target + 0,50 mm` oraz zbyt niski próg `hybrid_force_g = 3500 g` (wyzwalający się na 84% warstw zwykłych dużych modeli) blokują domyślne włączenie Z-Control.
4. **Częściowe oderwanie (Partial Detachment):** `sp_det_fail_update()` wyłapuje pełne oderwanie od stołu, podczas gdy gotowe flagi `SGCURVE_F_WORK_DROP` i `SGCURVE_F_SHAPE_SHIFT` w `sgcurve.h` wstrzymują jedynie rampę `dl_ctl` na 4 warstwy.
5. **Zimny start lepkości na warstwach 1–20:** każdy nowy wydruk startuje od `visc_idx = 1,0×` do czasu rozgrzania `visc_body_n` przy `Z >= 5 mm`, nawet dla tej samej żywicy w tej samej temperaturze.
6. **Brak krótkiej relaksacji po UV na dużych nawisach:** cienkie mosty i nawisy wchodzą w odrywanie natychmiast po zgaszeniu UV przy niższej wytrzymałości wstępnej (*green strength*) niż po krótkiej `0,3–0,8 s` ciemnej polimeryzacji.

---

## 2. Planowane etapy i funkcje

### Etap 1 — Niezmiennicza względem obrotu średnica hydrauliczna 2D ($d_{\text{hyd}} = 4A / P$)
- **Pliki:** `mods/src/sgtap/sglayer_cc.h`, `mods/src/sgtap/sglayer.c`, `mods/src/sgtap/sglookahead.h`, `mods/src/sgtap/sgauto.h`, `sglayertest.c`, `sgautotest.c`
- **Założenia:**
  - Akumulacja dokładnego obwodu 2D $P$ per spójna składowa w `sglayer_cc.h` w trakcie istniejącego przebiegu scanline Union-Find: końce odcinków poziomych dają $2 \cdot N_{\text{runs}} \cdot \Delta y$, a różnica symetryczna przedziałów między wierszem $y-1$ i $y$ daje krawędzie pionowe $\times \Delta x$ (czysta arytmetyka całkowitoliczbowa, 0 B dodatkowego RAM-u).
  - Wyliczenie średnicy hydraulicznej wyspy $d_{\text{hyd}} = 4 A_{\text{max\_isl}} / P_{\text{max\_isl}}$ (mm) i podanie jej do `sgauto_update_viscosity_ex()` zamiast 1D `chord_mm` (z zachowaniem kolumny `chord_mm` w logach).
- **Kryterium odbioru:** obrót cienkiej ścianki lub drążonego profilu o 90° w `sglayertest` / `sgautotest` zmienia $d_{\text{hyd}}$ i `visc_idx` o `< 1%`.

### Etap 2 — Predykcyjny Feed-Forward Lookahead (`N+1..N+3`)
- **Pliki:** `mods/src/sgtap/sgauto.h`, `mods/src/sgtap/sgdl.c`, `mods/src/sgtap/sgtilt.c`, `mods/src/sgtap/sgwait.c`
- **Założenia:**
  - **Pre-kondycjonowanie przed nawisem (`SGLA_F_OVERHANG_AHEAD`, `next_new_area_cm2 >= 2,0 cm²`):** łagodniejsze lądowanie Return S2 i szerszy `ret_ang` już przy powrocie *na* warstwę nawisu, aby fala hydrauliczna nie rozrywała świeżego niepodpartego mostu.
  - **Chirurgiczny 1-warstwowy Auto-Slow (`SGLA_F_AREA_JUMP_AHEAD`):** gdy Lookahead potwierdza nagły skok przekroju na `N+1` i stabilizację na `N+2`, zastosowanie dokładnego 1-warstwowego pre-spowolnienia zamiast reaktywnego 3-warstwowego `as_rem = 3`.
  - **Wyprzedzające otwarcie kąta reflow (`next_max_isl_cm2`):** podanie `next_max_isl_cm2` do `sp_auto_gate` przed startem odrywania (nawet przed wysyłką `N+1` po SPI).
- **Kryterium odbioru:** `0` nowych alertów `HIGH` w Tilt Sim Lab A/B; mniejsze piki siły na mostach i krótsze przejścia na `KorokDiorama` / `DD_Pumpkin`.

### Etap 3 — Z-Control v2 o zerowym narzucie na zwykłych warstwach
- **Pliki:** `mods/src/sgtap/sgzctrl.h`, `mods/src/sgtap/sgcpl.c`, `mods/src/sgtap/sgzctrltest.c`
- **Założenia:**
  - **Równoległy dojazd Z powyżej `z_target + 1,0 mm`:** zezwolenie na zjazd Z równolegle z powrotem Tiltu do bezpiecznej wysokości `z_target + 1,0 mm` (ponad `SGZC_TILT_INTERLOCK_MM`) zamiast `SG_Z_STOP(0)` na `+3,0 mm` — odzyskuje `~1,5 s/warstwę`.
  - **Reaktywne ograniczenie siły bez przymusowego stopu na `z_cushion`:** płynny przelot zwykłych warstw do `z_target`; hamowanie 40 Hz (`sgzc_reactive_brake`) włącza się dopiero powyżej `0,65 * f_cap_g` lub przy wysokim przewidywanym impulsie Stefana (`visc_idx * d_hyd^4`) — cel: `0,0 s` narzutu na lekkich warstwach.
  - **Ścisły Hybrydowy Z-Lift tylko na przyssawki:** wyzwalanie wyłącznie gdy sam Tilt ma realny problem: `(suction_state == 2 && cav_persist)` LUB `(reb_lost / plateau_deg >= 40° && peak_g >= 0,90 * lim_max)` — spadek wyzwoleń na `DD_Pumpkin` z `84%` do `< 2%`.
- **Kryterium odbioru:** bilans `wait_ms/expo_ms/peel_ms/ret_ms` z realnych wydruków wykazuje `< 0,2 s/warstwę` narzutu bez przyssawek przy zachowaniu `>= 60%` redukcji docisku na prawdziwej przyssawce.

### Etap 4 — Dwupoziomowy detektor częściowego oderwania (Partial Detachment)
- **Pliki:** `mods/src/sgtap/sgcurve.h`, `mods/src/sgtap/sgpeel.c`, `mods/src/sgtap/sgtilt.c`, `sgcurvetest.c`, `sgpeeltest.c`
- **Założenia:**
  - Łączenie `SGCURVE_F_WORK_DROP` (`work_gdeg / cm2 < 0,55 * ema`) i `SGCURVE_F_SHAPE_SHIFT` (`shape_r < 72%`) przez 3 kolejne warstwy **wyłącznie wtedy**, gdy Lookahead potwierdza stabilną geometrię (`overlap_ratio > 0,85` i `|Δcm2| < 10%`) oraz `Z` jest poza oknem wynurzenia stolika z żywicy (`10–15 mm`).
  - Ciche ostrzeżenie 1. poziomu (`partial_detach`) w `live.json` / Telemetry Studio, gdy na płycie z wieloma detalami oderwie się część z nich.

### Etap 5 — Pamięć lepkości żywicy ($\eta(T)$) i adaptacyjny `wait_after_cure`
- **Pliki:** `mods/src/sgtap/sgauto.h`, `mods/src/sgtap/sgexpo.c`, `mods/src/sgtap/sgcpl.c`, `mods/customer/mod/sgwebd.tcl`
- **Założenia:**
  - Zapisywanie nauczonego `visc_idx` (oraz temperatury `tank_c` na 16K) w Resin Profile, aby warstwy `1..20` startowały z właściwą lepkością żywicy zamiast `1,0×`.
  - Opcjonalna krótka relaksacja `wait_after_cure` (`0,3–0,8 s`) w `CPL STAGE3` uruchamiana wyłącznie na warstwach z dużym nawisem / cienką szyjką (`new_area_cm2 >= 2,0` lub `f_neck < 0,75`).

### Etap 6 — Budżet miejsca `/customer` UBIFS pod OTA
- **Pliki:** `mods/customer/mod/cfw_update.sh`, `tools/minify_www.py`
- **Założenia:**
  - Ponieważ `cfw_update.sh` wcześniej tworzy i weryfikuje `gzip -t` pełną kopię `mod_<ts>.tar.gz` na `/media/mmcblk0p2`, rozważenie bezpiecznego zwalniania starego `app.gz.bin` przed zapisem nowej wersji przy ciasnym UBIFS oraz pakowanie `zopfli` w buildach wydaniowych dla zachowania `>= 350 KB` zapasu OTA na 12K/M5U.

---

## 3. Obowiązkowa bramka weryfikacyjna (wg `tilt_physics_notes_PL.md`)

1. Testy hostowe C z ASan/UBSan (`sgautotest` S4U + M5U, `sgdltest`, `sgpeeltest`, `sgcurvetest`, `sglayertest`, `sglookaheadtest`, `sgcpltest`, `sgzctrltest`).
2. Replay A/B w Tilt Sim Lab na całej bibliotece przypadków (`KorokDiorama`, `DD_Pumpkin`, `auto_mode_test`, `Aaliyah`, `suction`): `0` nowych alertów `HIGH`, `0` `EARLY_STOP` / `OVERLOAD_RUN`.
3. Porównanie bilansu `wait_ms/expo_ms/peel_ms/ret_ms` z `peel_log.csv` na realnych wydrukach przed wystawieniem opcji Z-Control v2 w WebGUI.
