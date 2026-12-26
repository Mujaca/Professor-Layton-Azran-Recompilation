# AGENTS.md – Regeln für Agenten in diesem Repo

Projekt: *Professor Layton and the Azran Legacy* (3DS, EUR) als **rein statische
Recompilation** nativ auf dem PC. Recompiler (`core/tools/recomp`) und Runtime
(`core/runtime`) sind unser gemeinsamer Core, eingebunden als Git-Submodul
`core/` (<https://github.com/Mujaca/3DS-Recomp-Core>). Kein Emulator im Produkt.

Lies vor jeder Arbeit: dieses Dokument, `docs/ROADMAP.md` (Ziel + aktueller
Meilenstein), `docs/WORKAROUNDS.md` (bekannte Schulden). Fakten zu 3DS-Interna
stehen in `docs/REFERENCE.md`.

## 1. Das Ziel ist fest

* Ziel und Meilensteine stehen in `docs/ROADMAP.md`. **Nur der Mensch ändert
  sie.** Ein Agent darf Abnahmekriterien nicht umdeuten, abschwächen oder
  „renegotiieren“. Ist ein Kriterium unerreichbar: aufhören und berichten.
* Fortschritt = **Frontier-Metrik** (`python tools/frontier.py`): wie weit der
  *unveränderte* Spielcode im natürlichen Boot mit Azahars Referenzspur
  übereinstimmt. Screenshots/Pixel-Korrelationen sind **keine** Metrik, solange
  das Spiel seine Frames nicht selbst rendert.

## 2. Verbotene Mittel (gelten nie als Fortschritt)

1. **Gastspeicher fälschen**: feste Werte an Spieladressen schreiben (`POKE`),
   Rückgabewerte erzwingen (`RETFORCE`), Spielfunktionen mit erfundenen
   Argumenten direkt aufrufen (`PRECALL`, `FRAME_LOOP`).
2. **Bild nachbauen**: Quads/Texturen/Referenzbilder aus Host-Dateien zeichnen,
   die das Spiel nicht selbst über GSP/PICA geschickt hat.
3. **Spielcode patchen**, um einen Fehler der Runtime zu verdecken. Ein Fehler
   im Gast ist fast immer ein Fehler in Recompiler, Kernel oder Service.
   Ursache dort beheben.
4. **Adressspezifischer Code** in `core/`. Der Core gilt fuer alle Spiele; was nur Layton
   betrifft, gehoert in dieses Repo (`game.json`, `seeds.txt`, `port/*.c`).

Ist ein Workaround kurzfristig unvermeidbar, darf er **nur** als Eintrag in
`tools/workarounds/code_patches.json` bzw. `port/*.c` (Schnittstelle
`core/runtime/game_port.h`) entstehen,
mit Begründung und einem Eintrag in `docs/WORKAROUNDS.md`. Ziel ist, dass
diese Liste schrumpft, nicht wächst.

## 3. Arbeitsweise

* **Eine Hypothese → ein Experiment → ein Ergebnis.** Vorher den Befund
  mit `tools/g3ds.py` (trace-diff, guest-refs, guest-watch, callgraph) belegen.
* Azahar (`tools/azahar`, Submodul) ist **nur Referenz**: Quellcode lesen,
  Referenzspuren aufnehmen, vergleichen. Kein Azahar-Code wird gelinkt.
  Übernommenes Wissen wird nativ in `core/runtime/` implementiert.
* **Aenderungen am Core** werden im Core-Repo committet, nicht nur hier im
  Submodul-Ordner; danach den Submodul-Stand in diesem Repo mitcommitten. Er
  muss auf einen Commit zeigen, der im Core-Remote liegt. Der Core wird auch
  von anderen Spielen benutzt: `python core/tools/check.py` muss gruen sein.
* Wegwerfskripte gehören nach `scratch/` (in `.gitignore`), nicht nach
  `tools/`. Neue Tools in `tools/` nur, wenn sie dauerhaft gebraucht werden
  und in `docs/TOOLS.md` stehen.
* **Ohne Ton testen:** Jeder Start von `port.exe` durch einen Agenten läuft
  stumm: `HLE_MUTE=1` in der Umgebung setzen oder `--mute` übergeben
  (Testläufe mit `--deterministic`/`--shot`/`--frames` sind ohnehin stumm).
  Der Mensch spielt oft parallel; Ton aus Agentenläufen stört.
* Keine neuen Umgebungsvariablen als Schalter für Spielverhalten. Erlaubt
  sind nur Diagnose-/Log-Schalter (`HLE_LOG`, `HLE_TRACE`, …), die
  Gastzustand nicht verändern.

## 4. Definition of Done für jeden Commit

```powershell
python tools/check.py
```

muss grün sein (Recompiler-Selbsttests, Tool-Selbsttests, Build,
Frontier ≥ letzter Stand in `docs/ROADMAP.md`). Ein Commit pro abgeschlossenem
Schritt, nicht pro Notiz. Doku-Updates gehören in denselben Commit wie der Code.

## 5. Was dokumentiert wird

* `docs/ROADMAP.md` – nur der Mensch ändert Ziel/Meilensteine; der Agent trägt
  den gemessenen Frontier-Stand ein.
* `docs/REFERENCE.md` – **verifizierte**, allgemeine 3DS-Fakten (IPC, GSP,
  PICA, RomFS …). Keine Projekt-Tagebücher, keine Adresslisten von Experimenten.
* `docs/WORKAROUNDS.md` – jede Abweichung vom unveränderten Spielcode.
* Erkenntnisse über Spieladressen gehören als Kommentar an den Code, der sie
  braucht, oder in `docs/GAME_NOTES.md` (kurz halten).
