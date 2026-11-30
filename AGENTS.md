# AGENTS.md — zasady pracy dla agentów (Codex / Claude Code)

Tree of Legends: gra w Unreal Engine 5.8 (C++ + Blueprint). Swobodne cięcie drzew, fizyczne chwytanie obiektów z masą, materiały i topory (Wood, Iron, Tungsten, Mithril). Najpierw Singleplayer, potem Co-op 2–4 graczy na Listen Server (Steam).

Źródło prawdy o planie i statusie: Notion → „Tree of Legends — Master Project” (strony 06 Roadmap, 11 Development Tasks, 12 Build & Test Reports, 13 Status & Plan).

## Najważniejsze zasady

1. **Nie psuć tego, co działa.** Zachować istniejące mechaniki cięcia, balans topora (decyzja z 17.10.2026) i zasoby. Nie przepisywać grafów Blueprint ani assetów wejścia bez potrzeby.
2. **Nic nie jest „Done” bez rzeczywistego testu.** Wynik testu (PASS/FAIL, liczby, plik wyników) trafia do Notion → 12 Build & Test Reports.
3. **Hot reload tylko dla zmian w `.cpp`.** Zmiana nagłówka `UCLASS`/`USTRUCT`/`UPROPERTY`/`UFUNCTION` = zamknij edytor → zbuduj → uruchom ponownie. Hot reload nagłówków kilka razy wywalił edytor (26.11, 27.11).
4. **Zmiany assetów `.uasset`/`.umap` przy otwartym edytorze robić przez edytor (MCP), nie przez pliki.** Reparent Blueprintów i przenoszenie Content tylko z backupem.
5. **Multiplayer: serwer decyduje.** Cięcie, chwytanie, sklep, pieniądze i sprzedaż liczone na serwerze; klient wysyła tylko prośbę (Server RPC). Kwoty w jednostkach całkowitych (`ValueMinor`), bez floatów.
6. **Git:** pracuj na gałęzi, nie bezpośrednio na `main`. Commit / push / merge tylko na prośbę użytkownika. Assety są w Git LFS (`.gitattributes`).

## Budowanie

- Silnik: `C:\Program Files\Epic Games\UE_5.8`.
- Edytor (przy zamkniętym edytorze):
  `"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" Tree_of_LegendsEditor Win64 Development -Project="<ścieżka>\Tree_of_Legends.uproject" -WaitMutex`
- Moduł ma `bUseUnity = false` — każdy `.cpp` musi sam dołączać potrzebne nagłówki.
- Gra: target `Tree_of_Legends` (Game). Loading screen przez MoviePlayer działa tylko poza PIE (w PIE jest fallback).

## Struktura

- `Source/Tree_of_Legends/` — cały kod C++ z prefiksem `TOL`:
  - Cięcie: `TOLCutTraceComponent`, `TOLCutMeshData`, `TOLCutFragment`, `TOLCutValuation`, `TOLCutSettings` (ścieżki tabel w ustawieniach, nie na sztywno), `TOLTreeActivationSubsystem`, `TOLTreeLeafSubsystem`.
  - Chwytanie: `TOLGrabComponent`, `TOLHand`.
  - Postać: `TOLSprintComponent` + `TOLSprintSubsystem`. Uwaga: `B_Character` dziedziczy z `ACharacter`, **nie** z `ATOLCharacter`, więc kod w `ATOLCharacter` nie działa w grze.
  - UI: `TOLMainMenuWidget`, `TOLSettings*`, `TOLSaveMenu*`, `TOLMultiplayerMenuWidget`, `TOLAxeHud`, `TOLCenterHint`, `TOLLoadingScreen*`.
  - Zapis: `TOLSaveSubsystem`, `TOLSaveGame`, `TOLWorldSave` (las: ścięte drzewa, kłody).
  - Sieć: `TOLSessionSubsystem`, `TOLForestNet`, `TOLNetLibrary`.
- `Content/` — Blueprinty (`B_Character`, `BP_Tree_Procedural`, `BP_ShopCounter`, `BP_SellPlate`), dane (`Content/Data`: `DT_Axe`, `DT_Tree`), UI (`Content/UI`).
- `Tests/<System>/*.py` — testy PIE w Pythonie edytora. `Saved/*Tests.py` — starsze testy regresji (część ma ścieżki sprzed reorganizacji Content).

## Testowanie

- Testy uruchamiane w prawdziwym PIE na mapie `TEST` (multiplayer: 2 instancje PIE, Listen Server).
- Edytor sterowany przez MCP (`unreal-mcp`, `http://127.0.0.1:8000/mcp`). Zdalne wykonywanie Pythona jest wyłączone: uruchom PIE, znajdź pole „Cmd” w Slate i wpisz `py "<pełna ścieżka do skryptu>"`.
- `Esc` zatrzymuje PIE — menu pauzy otwierać przez wstrzyknięcie `IA_Menu`.
- Wyniki testów zapisywane są jako JSON w `Saved/` (np. `CutSweepResults.json`, `GrabAcceptanceResults.json`).
- Ważne zestawy: `Tests/Cutting/SweepPIE.py`, `Tests/Grabbing/RunPIE.py`, `Tests/Foliage/FoliagePIE.py`, `Tests/Save/ForestSavePIE.py`, `Tests/Multiplayer/ReplicationPIE.py`, `Tests/Sprint/SprintPIE.py`.
- PIE w tle jest dławiony — przy testach fizyki trzymaj okno edytora na wierzchu.

## Styl kodu

- Konwencje Unreal: `U`/`A`/`F`/`E` prefiksy, `UPROPERTY`/`UFUNCTION` z kategorią, `TObjectPtr`, brak surowych `new`.
- Nowa logika rozgrywki w C++ (komponent/subsystem), Blueprint tylko podpina i konfiguruje.
- Logi z kategorią i konkretnym powodem odrzucenia (np. „Chop rejected: …”), żeby testy mogły je sprawdzić.
