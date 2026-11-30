# Tree of Legends — Patch Notes

## 0.0.6 — 30.11.2026

Co-op update: wspólne noszenie ciężkich kłód, czat, lista graczy z przelewami i obsługa rozłączeń.

### Nowości

**Wspólne noszenie (Co-op)**
- Jeden gracz unosi maksymalnie **50 kg**. Każdy kolejny gracz dodaje 50 kg: 2 graczy = 100 kg, 3 graczy = 150 kg, 4 graczy = 200 kg.
- Za mało graczy: kłoda zostaje na ziemi, a pod celownikiem pojawia się „Too heavy — need X players (Y/X)”. Gdy dołączy brakujący gracz, kłoda się podnosi.
- Każdy gracz trzyma kłodę w swoim miejscu. Kłoda porusza się wypadkową ruchów wszystkich i obraca się, gdy gracze idą w różne strony.
- Gdy ktoś puści i udźwigu zabraknie, kłoda spokojnie opada. Pozostali dalej ją trzymają i czekają na pomoc.
- Ponad 200 kg nie da się podnieść nawet w 4 osoby: „Too heavy — cut it first”. Najpierw trzeba pociąć kłodę.
- Prędkość chodu zależy od części masy, którą niesie dany gracz.
- Podniesiona kłoda nie pcha i nie podnosi graczy.

**Czat (multiplayer)**
- **T** otwiera czat, **Enter** wysyła, **Esc** zamyka.
- Wiadomości znikają po kilku sekundach i wracają po otwarciu czatu.
- Komunikaty systemowe: gracz dołączył / wyszedł / został wyrzucony przez hosta.
- Maks. 120 znaków i ochrona przed spamem (serwer).

**Lista graczy i przelewy**
- Trzymanie **Tab** pokazuje listę graczy: imię, oznaczenie HOST, ping i stan konta.
- Prawy przycisk myszy przy otwartej liście włącza kursor.
- **Send $** przelewa pieniądze innemu graczowi. Serwer sprawdza kwotę i stan konta, a obaj gracze dostają potwierdzenie w czacie.
- Host może wyrzucić gracza (**Kick**) prosto z listy.

**Rozłączenia**
- Po powrocie do menu klient widzi okno z jasnym komunikatem: „The host has left the game”, „Removed from the game” albo „Connection lost”.
- Gdy host przestanie odpowiadać, klient po 3 s widzi pasek „Connection to the host lost — Waiting for the host…”.
- Gra wraca do menu po 20 s zamiast po 60–80 s.

### Zmiany balansu
- Drewno jest lżejsze. Nowa gęstość w `DT_Tree` (kolumna *Density Kg M3*): Birch 350, Oak 400, Ancient 400, Iron 600 kg/m³.
- Krótki kawałek pnia waży ok. 50 kg (1 gracz), dłuższy 100–150 kg (2–3 graczy), a całe ścięte drzewo ponad 200 kg — trzeba je pociąć.
- Limit chwytu zmieniony z 250 kg na 50 kg na gracza.

### Dla deweloperów
- Komenda edytora `TOL.AddTreeDensityColumn` dodaje kolumnę gęstości do struktury `S_Tree`.
- Nowe testy PIE:
  - `Tests/Grabbing/SharePIE.py`, `MakeLogPIE.py`, `DensityPIE.py`;
  - `Tests/Multiplayer/ChatPIE.py`, `ScoreboardPIE.py`, `DisconnectPIE.py`.
- Testy wspólnego noszenia: 15/15 PASS w PIE (1–4 graczy, Listen Server).

### Znane problemy
- Niesprawdzone przez Steam na dwóch komputerach ani z opóźnieniem sieci.
- BUG-001 (unoszenie się graczy na trzymanych kłodach) poprawiony tylko częściowo.
- BUG-002: trzymana kłoda zachowuje się inaczej u hosta i u klienta.
- Pieniądze ze sprzedaży wspólnie niesionej kłody idą do jednego gracza; podziału jeszcze nie ma.
- Portfel klienta nie jest zapisywany po wyjściu z gry hosta.
- Na mapie World nie ma płyty sprzedaży.
