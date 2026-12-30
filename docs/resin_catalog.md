# Katalog żywic do Tilt Physics

[Otwórz katalog Excel](resin_catalog.xlsx) · [Plan badań Tilt Physics](plans/plan_tilt_physics_v2_PL.md#42-proponowane-zmiany-i-kolejność-prób)

Katalog służy do porównywania właściwości materiału z reakcją drukarki. **Dane zapisujemy w istniejącym pliku XLSX.** Firmware nie pobiera z niego nastaw. Ten dokument opisuje sposób pracy, a aktualne wartości i źródła znajdują się w arkuszu.

## Dodawanie żywicy lub kolejnej partii

1. W arkuszu **Żywice** wyszukaj producenta i wariant. Nowej formulacji nadaj unikalne ID, np. `ST05`, jeśli jest wolne. Zachowuj istniejące ID, bo łączą wpisy we wszystkich arkuszach. Dla kolejnej partii tej samej formulacji użyj dotychczasowego ID i wpisz partię w **Pomiarach**.
2. Zapisz rodzaj źródła, link, wersję lub datę i stronę dokumentu. Przy rozbieżności zachowaj oba odczyty w uwagach wraz ze źródłami. TDS opisuje parametry techniczne, SDS dotyczy bezpieczeństwa i może zawierać tylko część danych.
3. Wpisz dolną i górną granicę. Dla jednej wartości wpisz ją w obu kolumnach. Puste pole oznacza brak danych. **Bursztynowy** oznacza niepewną jednostkę lub warunki pomiaru. **Czerwony** w katalogu ostrzega o powtórzonym ID lub odwróconych granicach lepkości albo gęstości.
4. W **Mechanice** wybierz ID i dopisz właściwości próbki, normę i stan utwardzenia. W **Druku** dodaj osobny wiersz dla każdej kombinacji drukarki i grubości warstwy. Skala Shore A różni się od D. Wyniki po dodatkowym UV nie określają limitu siły dla świeżej warstwy.
5. Po zapisie otwórz plik ponownie. Sprawdź listy ID, filtry, linki i wcześniejsze pomiary. Przy rozszerzaniu arkuszy sprawdź zakres filtrów i formatowania. Lista `ResinIDs` obejmuje początkowo `Żywice!A5:A504`.

## Przykład pracy z logiem po zmianie temperatury

Dla wydruku ze zmianą nastawy z 30 na 35°C dodaj w **Pomiarach** dwa wiersze z tym samym ID i nazwą logu. Pierwszy obejmuje stabilny odcinek przed zmianą, drugi po ustaleniu temperatury. Okres nagrzewania opisz oddzielnie. W **Cel °C** wpisz nastawę, w **Kuweta °C** rzeczywisty odczyt. Jeśli go brakuje, zostaw pole puste.

- Porównuj tę samą partię, drukarkę, wersję firmware, preset i grubość warstwy. Dobierz podobne pola największej wyspy i wysokości Z od 5 mm. Pomiń raft, przyssanie i anomalie. W uwagach zapisz częstotliwość tensometru i przyczynę wykluczeń.
- Zapisz zakres warstw i liczbę przyjętych warstw. Dla metryk podaj mediany. Gdy liczba ważnych próbek różni się między metrykami, zaznacz to w uwagach.
- **Ogon ms** mierzy czas od 300 ms po piku docisku do spadku siły o połowę względem tego punktu. Gdy obserwacja kończy się przed przecięciem, zapisz w uwagach dolną granicę i pomiń tę próbkę w medianie czasu. Brak pomiaru nie oznacza 0 ms.
- **visc_idx** to bezwymiarowy wskaźnik zachowania żywicy w drukarce. Lepkość laboratoryjna ma jednostkę mPa·s (1 cP = 1 mPa·s). Porównuj ją przy znanej temperaturze i metodzie pomiaru. Nie przeliczaj wskaźnika bezpośrednio na mPa·s.

## Punkty odniesienia do dalszej weryfikacji

| ID | Materiał | Co sprawdzić przy aktualizacji |
|---|---|---|
| EL03 | ELEGOO ABS-Like 3.0 Pro | SDS z 08.01.2025, s. 5. Plik źródłowy poza repozytorium. Uzupełnić mechanikę z TDS. |
| SU01 / AC02 | SUNLU ABS-Like UV / Anycubic ABS-Like Resin Pro 2 | Porównać kopię ze Scribd i opis dystrybutora z kartami producentów. |
| PH01 / PH02 | Phrozen Aqua Hyperfine / RPG | Potwierdzić znaczenie liczby 30 w polu lepkości przed wpisaniem temperatury. |
| ST01–ST04 | Siraya Tech Fast Basic, Fast Tough, Tenacious 65D, Tenacious Flex 70A | Potwierdzić jednostki w [kartach Siraya Tech](https://siraya.tech/pages/tds). Zachować oryginalne odczyty do czasu weryfikacji. |
