# Werkzeuge

Die Layton-Werkzeuge liegen in `tools/`. Recompiler, Runtime und deren
Selbsttests liegen im Submodul `core/` (`git submodule update --init core`);
`tools/corepath.py` macht sie fuer die Werkzeuge hier erreichbar. Wegwerfskripte gehören nach `scratch/`
(nicht versioniert).

## Pipeline

| Befehl | Zweck |
|---|---|
| `python core/tools/prepare.py --game .` | Dump → `out/exefs/`, `out/segments.json`, `out/romfs/`, `out/romfs_image.bin` (ruft `build.py` beim ersten Mal selbst auf) |
| `python tools/build.py` | Dump → Patches → Core (Recompiler → C → `out/port.exe`); uebersetzt nur Geaendertes (`--no-gen`, `--pristine`, `--prepare`, `--exe`) |
| `python tools/frontier.py` | **Fortschrittsmetrik**: natürlicher Boot gegen Azahar-Referenz |
| `python tools/check.py` | Gate vor jedem Commit (Tests + Build + Frontier) |
| `python tools/scene.py <szene>` | Standard-Szene aus Fixture-Spielstand anfahren, Bild/Log/WAV/Profil nach `scratch/scene/<szene>/` (siehe unten) |
| `python tools/modkit.py <befehl>` | RomFS-Dateien und `.fa`-Eintraege aus dem eigenen Dump auflisten/entpacken, Test-Mod erzeugen (siehe unten) |
| `python tools/rendercmp.py <A> <B>` | Bildvergleich Software- gegen Hardware-Renderer auf denselben Gast-Frames (M9, siehe Szenen) |
| `python tools/builder.py check\|build ...` | Dumppruefung + kompletter Bau in einen Ausgabeordner (Builder-Paket, siehe unten) |
| `python tools/make_builder.py [--target linux --sdl D]` | Builder-Paket (ZIP bzw. tar.gz fuer Endnutzer) aus Repo + Artefakt-Cache bauen (siehe unten) |

## Szenen (`tools/scene.py`)

Faehrt Standard-Szenen reproduzierbar an, ohne Durchklicken:

```powershell
python tools/scene.py --list                     # Szenen + vorhandene Fixtures
python tools/scene.py froenborg raetsel1 --repro # zwei Laeufe je Szene, Bildfolgen vergleichen
python tools/scene.py titel                      # Titelmenue (~1 min)
python tools/scene.py namenseingabe              # Tastatur nach "New Game" (~1 min)
python tools/scene.py erste-szene                # neues Spiel, erste Prolog-Szene (~2 min)
python tools/scene.py raetsel1-neu               # neues Spiel bis Titelkarte Raetsel 001 (~3 min)
python tools/scene.py froenborg --renderer soft  # Continue Slot 1: 3D-Dialog Froenborg (~2 min)
python tools/scene.py raetsel1 --wav --profile   # Continue Slot 2 (Spielstand nach Raetsel 001)
python tools/scene.py fixture-raetsel1           # erzeugt den Slot-2-Spielstand neu (~3 min)
python tools/scene.py daily-puzzle               # Bonuses -> Daily Puzzle -> Download ohne Netz (~5 min)
python tools/scene.py lupe                       # Continue -> Dialoge -> Lupenmodus im Luftschiff (~3 min, Test magnifier-mouse)
python tools/scene.py froenborg --every 150 --extra 600   # Bildfolge, 600 Gast-Frames laenger
python tools/scene.py titel --press touch@g2550:20:160:64 --target 2850   # eigene Eingaben
python tools/scene.py froenborg --renderer soft --tag soft --every 50      # -> scratch/scene/froenborg-soft/
```

* Je Lauf wird der Fixture-Spielstand `out/fixtures/saves/<fixture>/`
  (Layout wie `out/savedata`) in einen Temp-Ordner kopiert und per
  `--savedata` benutzt; die Fixture bleibt unveraendert. Fixtures sind
  Nutzer-Spielstaende und liegen deshalb unter `out/` (nicht eingecheckt).
* port.exe laeuft mit `--deterministic` (M18, docs/FRONTEND.md): virtuelle
  Zeit statt Wanduhr, VBlank im Gleichschritt mit der Fensterschleife. Zwei
  Laeufe liefern dieselbe Bildfolge, unabhaengig von Renderer und Last;
  `--realtime` schaltet das ab (dann gelten die Szenen-Zeiten nicht).
  Eingaben laufen als `--press` in **Gast-Frames** (`g`-Praefix), das Ende
  per `--frames-guest`. Standard `--renderer hw`. Echte Fenstereingaben
  ignoriert port.exe in diesem Modus (nur `--press` wirkt).
* `--tag T`: Ausgabe nach `scratch/scene/<szene>-T/` statt `<szene>/`
  (z. B. `soft`/`hw` fuer den Bildvergleich).
* `--scale N` (M17, nur HW): interne Aufloesung N; die nativen Bilder
  (`seq_*.png`, `ziel.png`) bleiben unveraendert (pixelgleich zu N = 1),
  zusaetzlich `hd_<gast>.png`/`hd_ziel.png` mit der Anzeige in
  interner Aufloesung (`port.exe --shot-scaled`).
* `--texture-filter none|linear|xbrz` (Standard `none`): Texturfilter der
  internen Aufloesung (docs/FRONTEND.md "Texturfilter"), wirkt nur auf die
  `hd_*`-Bilder. scene.py gibt den Wert immer explizit an `port.exe`
  weiter, damit `port.ini [display] texture_filter` Testlaeufe nicht
  veraendert.
* SW/HW-Bildvergleich (M9): beide Renderer mit `--tag soft`/`--tag hw` und
  derselben `--every`-Folge fahren, dann
  `python tools/rendercmp.py scratch/scene/<szene>-soft scratch/scene/<szene>-hw`.
  Je Bild und Screen (oben 400x240, unten 320x240): mittlere absolute
  Abweichung je Kanal, Anteil Pixel mit max. Kanalabweichung > 8 und > 32,
  Maximum und Cluster grosser Abweichungen (> 32, zusammenhaengend nach
  3x3-Dilatation, ab `--cluster-min` Pixeln, Standard 16) mit Bounding-Box.
  Ausgabe `<B>-cmp/`: `cmp.txt`, `cmp.json`, `heat_*.png` (schwarz gleich,
  dunkelblau 1..8, gelb 9..32, rot > 32) und `sheet_*.png` (A | B |
  Heatmap) fuer Bilder mit Cluster (`--sheets all`: alle). `--fail-cluster
  N`: Exit 1 ab einem Cluster mit N Pixeln. Spielbilder nur in `scratch/`.
  Selbsttest: `tools/selftest_tools.py` (synthetische Bilder). Stand und
  Befunde: `docs/GAME_NOTES.md`, Abschnitt "SW/HW-Bildvergleich".
* `--repro`: Szene zweimal fahren, SHA-1 der Bildfolge (`--every`, Standard
  50 Gast-Frames) und des Endbilds vergleichen; Exit 1 bei Abweichung.
  Stand 2026-11-26: `froenborg` und `raetsel1` je 89/89 Bilder gleich
  (g50..g4450), `fixture-raetsel1` g5000..g7200 in drei Laeufen 45/45.
* Ausgabe `scratch/scene/<szene>/`: `ziel.png` (Endbild 400x480),
  `seq_<gast>.png` (`--every N [--every-from M]`), `port.log`, `audio.wav`
  (`--wav`, `HLE_AUDIO_WAV`), `profil.txt` (`--profile [--profile-after S]`,
  Sampling-Profiler: Threads ~1000x/s anhalten, RIP per dbghelp/PDB
  aufloesen), `spielstand/` (Spielstand nach dem Lauf, z. B. Quelle fuer eine
  neue Fixture).
* Touch-Ziele mit vorhandenem Spielstand: New Game (160,64), Continue
  (160,118), Bonuses (160,172); Tastatur-"OK!" (160,225); Slots 1/2/3
  (160,35/106/175). `daily-puzzle`: Bonuses g2550, Slot 1 g2850, Daily
  Puzzle g3300, Dialog bis g5600, Download g5800, OK! g6000, Fehler-OK!
  g6300 (Konstanten `DAILY_*`).
  Zeitpunkte stehen in `SCENES` und sind an Bildfolgen ausgemessen
  (`--every N` in Gast-, `--every-host N` in Host-Frames).
* Fixtures: `froenborg` = Kopie der Nutzer-Spielstaende (Slot 1 "abc",
  Prologue End, Kapitel 1 Froenborg). `raetsel1` = dieselbe Kopie plus
  Slot 2, erzeugt mit `fixture-raetsel1` (neues Spiel, Raetsel 001 per
  Touch geloest, beim ersten Speicherangebot in Slot 2 gespeichert; danach
  `scratch/scene/fixture-raetsel1/spielstand/` nach
  `out/fixtures/saves/raetsel1/` kopieren). Der erste Speicherpunkt liegt
  **nach** Raetsel 001 (Prologende), daher landet `raetsel1` wie
  `froenborg` am Anfang von Kapitel 1; das Raetsel selbst zeigt
  `raetsel1-neu` (Titelkarte) bzw. `--target 5900` (Raster).
* Zeiten: Das Titelmenue nimmt Tipps erst ab ~g2450 an (`MENU` = g2550,
  GAME_NOTES); Continue -> Slot (g2850) -> "The Story So Far" weitertippen
  (ab g3300 alle 150) -> Froenborg-Dialog bei g4450. Auf Standbildern steht
  der Gast-Zaehler (Form `g<frame>+<host>`, Host-Frame = VBlank). Haenger
  bei Raetsel 001 (Bloecke 0x2E11xx) einmal im deterministischen Modus bei
  g6857 gesehen (damals wirkten Fenstereingaben noch), in fuenf
  Wiederholungen mit denselben Eingaben nicht (bis g7200 bildgleich); tritt
  er wieder auf, mit `--repro` pruefen.

## Modkit (`tools/modkit.py`, docs/MODDING.md)

Liest das eigene RomFS-Abbild `out/romfs_image.bin` (`--image` fuer ein
anderes); Ausgaben nach `scratch/modkit/` bzw. in den angegebenen Ordner,
nie ins Repo.

```powershell
python tools/modkit.py romfs-list [--find arc]                    # Level-3-Dateien
python tools/modkit.py romfs-extract lt6/arc/lt6_a.fa -o scratch/x.fa
python tools/modkit.py fa-list lt6/arc/lt6_uk.fa --find txt/uk/01   # ARC0-Eintraege
python tools/modkit.py fa-extract lt6/arc/lt6_uk.fa txt/uk/01/01_010020.xs --xscr
python tools/modkit.py make-testmod                 # -> mods/testmod-dialog/
python tools/modkit.py make-testmod --control --mods scratch/mods/ctl  # Kontrolle
```

* Level-5-Kompression (Methoden 0..4) ueber `fa_index.decompress`; Kodierer
  (`compress`) fuer alle Methoden, Huffman nur fuer kleine Alphabete
  (Selbsttests). `build_romfs`/`build_arc0` bauen synthetische Abbilder fuer
  die Selbsttests (`tools/selftest_tools.py` "modkit",
  `core/tests/romfs_overlay_test.py`).
* `--xscr` entpackt zusaetzlich die drei Abschnitte eines XSCR-Blocks
  (`.xs`); Abschnitt 2 enthaelt die Texte.
* `make-testmod`: Rezept fuer den Test-Mod (erste Dialogzeile nach dem
  Laden des Test-Spielstands, Szene `froenborg`). Ziel ist nur ueber
  Archiv/Eintrag/Position benannt (`TESTMOD_*` in modkit.py); der Text kommt
  aus dem eigenen Dump. Ergebnis liegt in `mods/` (ignoriert).
* Nachweis mit Szenen: `python tools/scene.py froenborg --tag tm --every 50
  --every-from 3000 --extra 300 --mods scratch/mods/tm` (bzw. `ctl`) und die
  Bildfolgen vergleichen (docs/MODDING.md, "Stand").

## Builder-Paket (Arbeitspaket 6)

Ein ZIP fuer Endnutzer: Starter `LaytonAzran.exe` (bis v0.4.0 `LaytonBuilder.exe`), eingebettetes Python
mit pyctr/pycryptodomex/capstone/ziglang, die Quellen des Baupfads und die
Lizenztexte. Kein Spielinhalt; der Nutzer waehlt seinen Dump, gebaut wird
auf seinem Rechner.

**`tools/builder.py`** (Treiber, im Paket und im Repo nutzbar):

```powershell
python tools/builder.py check "<dump>.3ds"                  # nur pruefen
python tools/builder.py build "<dump>.3ds" --game scratch/game [--keep-build]
```

* Pruefung (`check_dump`, Reihenfolge so, dass die Meldung hilft): Datei
  vorhanden; NCSD-Kopf (sonst Hinweis CIA/CXI/kein Dump); Partition 0 ist
  NCCH; Produktcode/Programm-ID stehen in `EDITIONS` (sechs europaeische Module,
  eines je Sprache; andere `CTR-P-AL6x` = falsche Region, sonst falsches Spiel;
  beide Felder sind nie verschluesselt); Datei nicht abgeschnitten; entschluesselt (ExeFS beginnt
  mit `.code`, RomFS mit `IVFC` - unabhaengig vom NoCrypto-Flag); SHA-256
  des ExeFS-`.code` = Eintrag in `EDITIONS` (Englisch und Deutsch, an Dumps
  geprueft). Die uebrigen Sprachen sind ungetestet: dort muss der entpackte Code
  bis auf das Sprachbyte (`LANG_OFFSET`) gleich sein (`CODE_MASKED_SHA256`). Meldungen englisch. Selbsttest mit synthetischen Koepfen:
  `tools/selftest_tools.py` ("Builder Dumppruefung").
* Bau: `game.json` (mit dem Produktcode der Ausgabe) und `seeds.txt` in den
  Zielordner schreiben, dann
  `tools/build.py --prepare --game <game> --rom <dump>` wie im Repo; Ergebnis im Repo-Layout `<game>/out/port.exe`,
  `out/exefs/`, `out/romfs/`, `out/romfs_image.bin`. port.exe findet die
  Daten auch bei Start aus `out/` (core/runtime/main.c `data_root_fallback`,
  docs/FRONTEND.md). Zwischenstaende (`gen_boot.c`, `gen/`, `obj/`, zig-Cache ueber
  `ZIG_GLOBAL_CACHE_DIR`/`ZIG_LOCAL_CACHE_DIR`) in `<game>/build`, nach
  Erfolg geloescht. Spielstaende, `port.ini`, Logs bleiben bei Neubau.
* Ausgabe zeilenweise; `@step`, `@progress`, `@error`, `@done` sind das
  Protokoll fuer den Starter.

**Starter** `tools/starter/starter.c` (+ `starter.rc`, `starter.manifest`):
Win32 in C, gebaut von `make_builder.py` mit dem gebuendelten zig.
Dateidialog, Drag & Drop auf Fenster oder exe, Kommandozeile
`LaytonAzran.exe <dump> [--out <ordner>] [--headless]`; startet
`python\python.exe src\tools\builder.py build ...` in einem Job-Objekt
(Schliessen bricht den Bau samt zig ab), zeigt Log, Schritt, Laufzeit und
Fortschritt, schreibt `<game>/builder.log`, legt nach Erfolg die
Verknuepfung `<game>/Play Professor Layton.lnk` an; Knopf "Play" startet
`out/port.exe` mit Arbeitsverzeichnis `<game>`. Standardausgabe: `game\`
neben dem Starter. `--headless` (Test/Skripte): kein Fenster, Exitcode des
Builders.

**Linux-Starter** `tools/starter/starter.sh` (im Paket `LaytonAzran`): dieselben
Aufrufe wie die exe (`<dump>`, `--headless`, `--prepare`, `--play`, `--out`).
Ohne Dump startet er das gebaute Spiel oder fragt nach (zenity, kdialog,
Terminal). Das Paket (`make_builder.py --target linux --sdl libSDL3.so.0`) hat
denselben Aufbau, Python von python-build-standalone (`ARTEFACTS_LINUX`) und
`lib/libSDL3.so.0`; `builder.py` legt sie neben `out/port`. SDL3 baut der
Workflow mit `tools/starter/build_sdl.sh` in ubuntu:22.04 aus dem Quellpaket.
Das Debian-Paket von SDL3 taugt nicht zum Beilegen: es haengt fest an libXss,
PulseAudio und PipeWire.

**RecompLauncher** (`recomplauncher.json`, liegt im Paket neben dem Starter;
Format: <https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md>).
Der Launcher schreibt nur nach `{data}` = `<spiel>/recompdata`, unser
Spielordner ist dort `{data}/game`.

* Einrichtung: `LaytonAzran.exe --prepare --game=<dump> --out <game>` ruft
  `builder.py prepare` ohne Fenster auf. Zeilen `progress <0..1> <Text>`; bei
  falschem Dump `wrong-input game <Grund>`, sonst steht der Grund zuletzt.
* Der Schritt laeuft nach jedem Update erneut. `built.txt` (Pruefsumme ueber
  `BUILD_INPUTS` und die zig-Version) passt noch: `progress 1 Already built`.
  Sonst Neubau aus den entpackten Daten, der Dump ist dann nicht noetig
  (`keeps_copy`, Marke `out/extracted.txt`). Beide Marken fehlen waehrend der
  Arbeit, ein Abbruch gilt also nie als fertig.
* Start: `LaytonAzran.exe --play --out <game> [Optionen]` startet
  `out/port.exe`, wartet und gibt den Exitcode weiter (20 = nicht gebaut).
* Neue oder umbenannte Schluessel in `port.ini` auch in `settings` der
  `recomplauncher.json` nachziehen. Selbsttest: "RecompLauncher-Datei".

**`tools/make_builder.py`** baut das ZIP reproduzierbar (Reihenfolge fest,
Zeitstempel = Commitzeit, Starter deterministisch) aus dem Repo und einem
Artefakt-Cache (Standard `scratch/builder-cache/`, `--cache`), Ziel
`scratch/builder-dist/` (`--out`). Ohne `--fetch` laedt das Skript nichts;
die Artefakte (Liste: `--print-artefacts`, Tabelle `ARTEFACTS`) muessen im
Cache liegen. `--fetch` laedt fehlende Artefakte von ihrer URL nach. In
jedem Fall werden die SHA-256 geprueft; nicht festgelegte Hashes (`None`)
brechen ab, `--allow-unpinned` gibt die gemessenen Werte zum Eintragen aus.

**Release per GitHub Actions:** `.github/workflows/release-builder.yml`
laeuft bei einem Tag `v*` (z. B. `git tag v0.1.0`, `git push origin
v0.1.0`) oder manuell ("Run workflow"): Windows-Runner, Python 3.12,
`python tools/make_builder.py --fetch --cache builder-cache --out dist`,
ZIP als Workflow-Artefakt; bei einem Tag zusaetzlich `gh release create`
mit dem ZIP und seiner SHA-256 in den Release-Notizen. Kein ROM noetig, das
Gate (`check.py`) laeuft dort nicht (braucht den Dump).

| Artefakt | Version | Quelle |
|---|---|---|
| `python-3.10.11-embed-amd64.zip` | 3.10.11 | <https://www.python.org/ftp/python/3.10.11/python-3.10.11-embed-amd64.zip> |
| `pyctr-0.7.6-py3-none-any.whl` | 0.7.6 | PyPI (`pyctr`) |
| `pycryptodomex-3.24.2-cp37-abi3-win_amd64.whl` | 3.24.2 | PyPI (`pycryptodomex`, Abhaengigkeit von pyctr) |
| `capstone-5.0.9-py3-none-win_amd64.whl` | 5.0.9 | PyPI (`capstone`) |
| `ziglang-0.17.1-py3-none-win_amd64.whl` | 0.17.1 | PyPI (`ziglang`) |

Die Wheels sind versionsunabhaengig (`py3-none`, `cp37-abi3`); ein anderes
Python 3 als Embeddable aendert nur die erste Zeile. keystone und Pillow
braucht der Baupfad nicht (pyctr importiert Pillow nur optional).
Paketinhalt aus dem Repo (`SRC_PATHS`): `LICENSE`, `game.json`,
`menu.json`, `seeds.txt`, `tools/builder.py`, `build.py`, `corepath.py`,
`tools/workarounds/`; aus dem Submodul (`CORE_PATHS`): `tools/build.py`,
`prepare.py`, `icon.py`, `menu_theme.py`, `upscale/apply.py`, `tools/recomp/`, `runtime/`, `third_party/` (versionierte und neue, nicht ignorierte Dateien; Endungen
von Spieldaten werden abgelehnt). Die `pythonXY._pth` des Pakets setzt den
Suchpfad (`Lib\site-packages`, `..\src\tools`,
`..\src\core\tools`), denn eingebettetes Python
ignoriert `PYTHONPATH` und den Skriptordner.

`--standin` (nur Test ohne Downloads): baut die Embeddable-Struktur aus der
laufenden CPython-Installation (Stdlib als `pythonXY.zip`, DLLs, `._pth`)
und kopiert die installierten Pakete per RECORD; Ergebnis
`*-STANDIN.zip`, `BUILDINFO.txt` markiert es. Nicht veroeffentlichen.

## Recompiler (`core/tools/recomp`)

```powershell
$env:PYTHONPATH = "core/tools"
python -m recomp.cli scan --in out/exefs/code_decomp.bin --prologues --json reports/recomp_stats_full.json
python -m recomp.cli gen  --in out/exefs/code_decomp.bin --out build/gen_boot.c --prologues --seed-pointers --trace --seed-file seeds.txt
python core/tests/mvp_selftest.py      # Instruktionssemantik (keystone + zig cc)
python core/tools/recomp_difftest.py   # Differenztest gegen Unicorn (ARM + Thumb-2)
python core/tools/vfp_difftest.py      # Differenztest VFP/Float gegen Unicorn
```

`core/tools/recomp_difftest.py`: erzeugt systematische und zufaellige
ARM-/Thumb-2-Folgen (Datenverarbeitung mit allen Shifts/S-Flags, adc/sbc/rsc,
mul/mla/umull/smull/smlal, clz/rev/extend, ubfx/sbfx/bfi/bfc, Saettigung,
Parallel-/Medienbefehle, ldr/str/ldrd/strd/ldm/stm mit allen Adressierungsarten,
bedingte Ausfuehrung inkl. IT-Bloecken). Jeder Fall laeuft einmal in Unicorn
(Referenz) und einmal als recompilierter C-Code; verglichen werden r0-r14,
NZCVQ/GE und ein Speicher-Digest.

Zusaetzlich gezielt abgedeckt (2026-11-24):

* `ldm`/`stm` in allen vier Adressierungsarten mit/ohne Writeback, `^`-Form
  (User-Registerbank; r0-r12) und `pc` in der Liste (Interworking-Sprung),
* `swp`/`swpb`, `ldrt`/`strt`/`ldrbt`/`strbt`/`ldrht`/`strht` (immer
  post-indexiert), negative Register-Offsets (`[r1, -r2, lsl #2]`),
* `mrs`/`msr` auf APSR-Feldern (NZCVQ und GE getrennt; MRS liefert
  zusaetzlich T-Bit und Modusbits 0x10),
* `smmul`/`smmla`/`smmls` (Ra liegt im oberen Wort), `smuad(x)`/`smusd(x)`,
  `smlad(x)`/`smlsd(x)` inkl. Q-Flag bei Ueberlauf, `smlald(x)`/`smlsld(x)`,
  `umaal`, `sxtab16`/`uxtab16` (16-Bit-Halbwort-Addition, ROR),
* Thumb-2-Breitformen mit Shift-Operanden (`add.w ..., ror #n`,
  `mov.w/mvn.w/cmp.w/tst.w ... ror #n`),
* gezielte 32-Bit-Thumb-2-Generatoren (`thumb_t32_cases`): alle 12-Bit-
  modifizierten Immediates inkl. der Muster, die C unberuehrt lassen; Shifts
  (Immediate/Register, 16- und 32-Bit, `rrx`/`rrxs`); `addw`/`subw` und
  SP-Arithmetik; `ldr/str/ldrb/...` mit allen Offsetformen (imm12, imm8
  pre/post, Register mit `lsl #0..3`, negativer Registeroffset). 16-Bit-
  Offsetformen, `[sp]`/`[pc]`, `ldrd`/`strd` (Basis nicht in {Rd,Rd+1}),
  `ldm`/`stm` in allen Modi, `mul.w`/`mla`/`mls`/`umull`/`smull`-Familie,
  Bitfeld-Grenzfaelle (`ubfx/sbfx/bfi/bfc` bei lsb/width 0/31/32, `usat`/
  `ssat`), sowie IT-Bloecke mit allen Befehlsklassen (16-/32-Bit-DP mit und
  ohne S, Shifts, MUL, CMP, Lade/Speichern mit Writeback, LDRD, LDM,
  PUSH/POP, MOVW, SMLABB), alle 15 IT-Masken und bedingte Spruenge im
  IT-Block.

Nicht Teil des Tests: `rbit` (ARM11 ist ARMv6K; RBIT wurde erst mit ARMv6T2/
ARMv7 eingefuehrt) und `setend` (in ARMv6 vorhanden, kommt im Spiel-Image
nicht vor).

```powershell
python core/tools/recomp_difftest.py --fast            # deterministisch, < 60 s
python core/tools/recomp_difftest.py --seeds 20 --count 2000 --mode arm
python core/tools/recomp_difftest.py --seed 7 --count 200
python core/tools/recomp_difftest.py --mode arm --quick --filter sbc
python core/tools/recomp_difftest.py --mode cf          # Kontrollfluss-Suite
```

`--fast` ist der feste Regressionlauf (Seed 1, systematische Faelle beider
Modi ohne Zusatz-Zufallsfolgen plus vier Kontrollfluss-Faelle); er umfasst
durch den breiten Thumb-2-Generator inzwischen ~1.900 Faelle und braucht auf
einem Entwicklungsrechner einige Minuten (die Zig-Kompilierung des erzeugten
C-Codes dominiert). `--seeds N` wiederholt denselben Lauf mit
N aufeinanderfolgenden Seeds (breiter Lauf, z. B. `--seeds 20 --count 2000`
je Modus; Laufzeit beachten).

Die Kontrollfluss-Suite (`--mode cf`) baut je Fall ein eigenes Programm aus
mehreren Funktionen (ARM/Thumb gemischt) und vergleicht gegen Unicorn:
bedingte Rueckkehr (`bxcc lr`, `popcc {pc}`, `ldrcc pc`, `movcc pc,lr`),
`ldm sp!,{..,pc}` mit Interworking, `blx reg/imm` in beide Richtungen,
Tail-Calls (`b`), Sprungtabellen (`add pc,pc,rN,lsl #2`,
`ldrls pc,[pc,rN,lsl #2]`, Thumb `tbb`/`tbh` inkl. 16-Bit-Offsets > 255 und
dem maximalen Byte-Offset 0xFF), alle IT-Masken,
`cbz`/`cbnz`-Schleifen und Fallthrough zwischen Funktionseinstiegen.
Verglichen werden r0-r14, NZCVQ/GE und der Daten-Digest.

Neue Semantikfehler zuerst hier reproduzieren und dann als festen Fall in
`core/tests/mvp_selftest.py` aufnehmen.

`core/tests/mvp_selftest.py` prueft ausserdem die Funktions-Hooks (Modding
Stufe C, `hook_tests`): synthetischer Code (Aufrufer, Blattfunktion,
rekursive Funktion) wird recompiliert; jede Funktion muss die Hook-Pruefung
tragen, `arm_hook_enter` mit C-Rueckrufen (before aendert Argument, replace
ueberspringt den Rumpf samt Seiteneffekt, after je Rekursionsebene mit
`entry`, Flags 0 = unveraendert, SP/r4 erhalten) und einmal durchgehend mit
Lua (`lua_host.c` + `mod_hooks.c`, Mod-Skript in `out/selftest/hooks_mods`).
Werkzeuge, die generierten Code linken (`self_trace.py`,
`recomp_difftest.py`, `vfp_difftest.py`), brauchen dafuer
`core/runtime/cpu/arm_hooks.c`.

`core/tools/vfp_difftest.py`: prueft die VFP-/Float-Semantik gegen Unicorn.
Erzeugt Arithmetik (f32/f64: add/sub/mul/div, abs/neg/sqrt), die
Multiply-Accumulate-Familie, alle VCVT-Richtungen inkl. Festkomma (`#fbits`),
VCMP/VCMPE + `vmrs APSR_nzcv`, `vmov` zwischen Kern- und VFP-Registern sowie
`vldr`/`vstr`/`vldm`/`vstm`/`vpush`/`vpop`. Jeder Fall laeuft mit mehreren
FPSCR-Varianten (3DS-Default `0x03C00010`: Default-NaN, FTZ, Rundung Richtung
Null; sowie IEEE-nearest, `+inf`/`-inf`, ohne FTZ/DN). Verglichen werden alle
s32/s64-Register, Kernregister, SP, FPSCR.NZCV und der Speicher-Digest.

```powershell
python core/tools/vfp_difftest.py --seed 7 --count 400
python core/tools/vfp_difftest.py --filter vcvt --count 200
```

NaN-Weitergabe der VMLA-Familie ist architektonisch
implementierungsabhaengig; der Generator verwendet dort keine NaN-Eingaben
(VCMP/VCVT/Arithmetik decken NaN-Faelle ab).

Der generierte Code bindet die heißen Helfer (`arm_ld`/`arm_st`,
`arm_cond`, `arm_mul`, `arm_shift_imm`/LSL, `arm_restore_sp`) als
`static inline` aus `core/runtime/cpu/arm_cpu.h` ein; die langsamen Fallbacks
(`*_slow`) behalten Diagnose (ARM_MEMWATCH*) und Fehlzugriffsbehandlung.
Häufige Datenverarbeitung ohne Shift (add/sub/mov/and/orr/bic/eor/cmp/cmn/
tst/teq) emittiert `emit.py::dp_inline` direkt als C-Ausdruck statt als
`arm_dp()`-Aufruf. Blockrate messen: `HLE_PERF=1 out/port.exe out/romfs
--frames 600`.

`tools/func_difftest.py`: **Funktions-Differenztest** auf echten
Gastzustand. `dump` startet den Port mit `ARM_DUMP=0xADDR:datei`; der
Diagnose-Hook in `core/runtime/cpu/arm_trace.c` schreibt beim ersten Erreichen
des Basisblocks Register, Flags und alle nichtleeren 4-KiB-Seiten des
Gast-Speichers (Codebereich ausgenommen) nach `scratch/`. `diff` laedt den
Schnappschuss in Unicorn, fuehrt dort die Originalbytes ab derselben
Adresse aus und ruft im Port-Build dieselbe `fn_XXXX`-Funktion aus
`build/obj/gen_*.o` mit identischem Zustand; danach werden Register, Flags
und Speicher verglichen. `--trace` vergleicht zusaetzlich die
Blockeingaenge (PC + Register + Flags je Port-Block).

```powershell
python tools/func_difftest.py dump --watch 0x0016A500 --out scratch/fd/snap.bin
python tools/func_difftest.py diff --snapshot scratch/fd/snap.bin --trace
```

Exit-Code 0 = identisch, 1 = Abweichung (oder der Port terminiert nicht,
wo das Original zurueckkehrt). Das Werkzeug veraendert keinen Gastzustand;
der Schnappschuss ist reine Diagnose (`ARM_DUMP`).

`tools/cosim.py`: **Co-Simulation im Blockgleichschritt**. `snapshot` startet
`port.exe` mit `ARM_DUMP=0xADDR:datei` (Diagnose, nur lesend) und sichert
Register, Flags und Gast-Speicher beim ersten Erreichen eines Basisblocks.
`run` fuehrt die Originalbytes ab derselben Adresse in Unicorn aus (jede
Instruktion gehookt) und ruft im Port-Build (`build/obj/gen_*.o`) dieselbe
Funktion mit identischem Zustand auf; der Harness zeichnet jeden Basisblock
mit r0-r15 und Flags auf. Beide Blockfolgen werden verglichen; bei der ersten
Abweichung werden Block, Vorgaengerblock (disassembliert), Register/Flags und
ueber einen zweiten Lauf mit Blocklimit die Speicherseiten an dieser
Blockgrenze ausgegeben. `--root` erlaubt einen fremden Arbeitsbaum.

```powershell
python tools/cosim.py snapshot --root . --watch 0x0016A500 --out scratch/cosim/snap.bin
python tools/cosim.py run --root . --snapshot scratch/cosim/snap.bin --context 12
```

Exit-Code 0 = Blockfolge, Register, Flags und Endzustand identisch, 1 =
Abweichung. Reines Testwerkzeug (Unicorn nur hier, nicht im Produkt); es
veraendert keinen Gastzustand.

`tools/cosim/sweep.py`: **Funktions-Sweep** auf echten Gastzustand. Ein
Portlauf mit `HLE_PERFMAP_FILE` (Standard 1200 Frames) liefert
`(pc, thread, count)` je Basisblock; geschnitten mit der Eintragstabelle
`{ 0xADDRu, fn_ADDR }` aus `build/gen_boot.c` ergibt das die ausgefuehrten
Funktionseinstiege. Plan-Reihenfolge: selten/haupt (Hauptthread, `<= --rare`
Laeufe), heiss/haupt, selten/neben, heiss/neben. Je Funktion wird per
`ARM_DUMP` am Einstieg ein Schnappschuss genommen (der Port wird beendet,
sobald die Datei stabil ist) und mit `func_difftest`-Technik blockgleich-
schrittig gegen Unicorn verglichen (Port-Code aus `build/obj/gen_*.o`,
Zeitlimit `--per-func`, Gesamtbudget `--budget`). Klassen: `gleich`,
`unicorn-ende:svc|tls|mem` (kein Befund), `abweichung:block|ende`,
`port-limit`, `snapshot-fehlend`. Ein Vorgaengerblock mit
`ldrex`/`strex`/`swp` markiert die Abweichung als Lock-/Fremdthread-Verdacht.
Unicorn laeuft mit dem Gastkontext (TLS, FPSCR, `FPEXC.EN`, CP10/CP11 in
CPACR), sonst endet der Vergleich an der ersten VFP-Instruktion.
Bericht: `scratch/sweep/report.md`, Einzelbefunde `fail_XXXXXXXX.txt`.

```powershell
python tools/cosim/sweep.py                                  # Perfmap + Sweep
python tools/cosim/sweep.py --reuse-perf out/cosim/perfmap.txt --max-funcs 20
python tools/cosim/sweep.py --sort addr --max-funcs 200       # Fortsetzung
python tools/cosim/sweep.py --only 0x0028F04C,0x0016A500
```

Reines Testwerkzeug (Unicorn nur hier), aendert keinen Gastzustand.

Zusatz-Diagnose im Port: `ARM_DUMP_LIST=0xADDR,...` + `ARM_DUMP_DIR=<verz>`
schreibt je Adresse hoechstens einen `ARMDMP01`-Schnappschuss nach
`<verz>/dump_XXXXXXXX.bin` (ein Lauf, viele Einstiege; nur lesend).

`seeds.txt`: zusätzliche Funktionseinstiege (z. B. aus
`out/missing_calls.txt`).

## Workarounds (`tools/workarounds`) – siehe docs/WORKAROUNDS.md

| Datei | Inhalt |
|---|---|
| `code_patches.json` + `apply.py` | Patches am Spielcode, prüft Originalbytes |

## Analyse (`tools/g3ds.py <befehl>`)

| Befehl | Zweck |
|---|---|
| `trace-diff <azahar.txt> <port.log> --table` | erste Divergenz der Dienstfolge |
| `diff-trace --ref ... --port ... --kind all` | ereignisgenauer Vergleich |
| `guest-refs 0xADDR` | statische Lese-/Schreibzugriffe auf eine Adresse |
| `callgraph writers/literals 0xADDR` | Aufrufer, Schreiber, Literal-Nutzung |
| `guest-run --until "<regex>"` | Port starten bis Logmuster |
| `guest-watch --write 0xADDR` | Laufzeit-Schreibzugriffe (ARM_MEMWATCH) |
| `guest-exp record/check` | Hypothesen-Experimente protokollieren |
| `where --run --thread n` | Wo hängt ein Gast-Thread? |
| `milestones`, `matrix`, `perfmap`, `framecheck` | Meilenstein-Check, A/B-Matrix, Profil, Bildcheck |

Selbsttest: `python tools/selftest_tools.py`.

## Runtime-Selbsttests (seit 2026-11-25 Teil von `tools/check.py`)

| Befehl | Zweck |
|---|---|
| `python core/tests/hid_shmem_test.py` | HID-Shared-Memory-Layout (Offsets/Groessen/Takt) gegen Azahar `hid.h`, liest `core/runtime/platform/hid_ring.h` |
| `python core/tests/hid_ring_test.py` | HID-Ring-Verhalten: Index-Umlauf (8/8/8/32), Tastenbits, Circle-Pad-Richtungsbits, `delta_additions`/`delta_removals`, Ereignis-Signalisierung, Touch ohne/mit Druck, Accelerometer-Ruhelage |
| `python core/tests/framebuffer_test.py` | Bildausgabe/FrameBufferInfo mit synthetischen Puffern |
| `python core/tests/y2r_test.py` | YUV→RGB-Konverter mit synthetischen Bildern |
| `python core/tests/fs_archive_test.py` | fs-Archive (SaveData/Ext/Shared/System): Host-Layout, Result-Codes, Datei-/Verzeichnisoperationen, Directory-Eintraege |
| `python core/tests/audio_test.py` | DSP-HLE-Dekodierung/Resampling (ADPCM inkl. s16-Verlauf, PCM8/16, lineare Interpolation mit Azahar-Rundung) |
| `python core/tests/vs_test.py [n]` | Vertex-Shading je Draw (dedupliziert, auf den Raster-Pool verteilt, `p_vs_shade_draw`) bitgleich gegen den seriellen Pfad (`p_load_attrs` + `p_vs_process` je Position): zufaellige VS-Programme inkl. Flusskontrolle, Swizzles, Uniforms, Sonderwerte (0, inf, NaN, Denormale), u8/u16-Indizes, Rundungsmodus des Aufrufers |
| `python core/tests/lua_host_test.py` | Lua-Mods (`core/runtime/modding/lua_host.c`, docs/MODDING.md Stufe B) mit synthetischen Skripten und falschem Gastspeicher: Sandbox (kein io/os/debug/package, require nur `scripts/` des Mods, keine Binaer-Chunks, feste Zufallssaat), `mem.*`/`input.*`/`host.*`/`guest.*`, Prioritaet bei `input.set`, Fehler-Isolation mit Traceback, Instruktionsbudget (auch gegen `pcall`/`xpcall`/Koroutinen), Funktions-Hooks (Stufe C) auf einer falschen Funktionstabelle (Adresspruefung, `regs`/`entry`, before/after/replace, Rueckgabewerte, Prioritaet, Fehler/Budget im Hook, Flags) |
| `python core/tests/dsp_hle_test.py` | DSP-HLE-Frame-Verarbeitung: Regionenwahl ueber Frame-Counter (inkl. Wraparound), Dirty-Bits, Status-Rueckschreiben, `u32_dsp`, Sleep-Reply nach zwei Frames, DSP-RAM-Nullung bei Initialize |

Nicht im Gate: `python core/tests/lighting_test.py [n]` vergleicht das
Fragment-Lighting (`p_compute_fragments`) mit einer getreuen C-Uebertragung
von Azahar `sw_lighting.cpp` fuer n zufaellige Registerzustaende (Standard
4000, Toleranz 1 LSB), prueft die perspektivkorrekte Interpolation von
View/Quaternion (Azahar `MakeScreenCoords`) und das 2-Byte-Schreiben von
D16-Tiefe (Azahar `SetDepth`/`EncodeD16`).

Diese Tests brauchen nur `zig cc` und laufen in Sekunden. Seit 2026-11-25
laufen `dsp_hle_test`, `audio_test`, `y2r_test`, `framebuffer_test`,
`fs_archive_test`, `frame_clock_test`, `sched_selftest`, `hid_ring_test`, seit
2026-11-26 `lighting_test`, `vs_test`, `romfs_overlay_test` und `lua_host_test` sowie
`core/tests/hw_test.py --warp` (D3D11-Renderer gegen Software-Pfad, WARP ohne
Grafikkarte) im Gate; vorher war ein HW-Commit mit roten Selbsttests
durchgerutscht.

## Diagnose-Umgebungsvariablen (verändern keinen Gastzustand)

`HLE_LOG=1`, `HLE_SRV_NAMES=1`, `HLE_IPC_LOG=<n>`, `HLE_TRACE=1`,
`ARM_WATCH=<hex>` (Treffer werden ab 0 nummeriert; zusaetzlich je 8 Woerter
ab `r0`, `r1` und `r5` als `[watchmem]`-Zeile), `ARM_MEMWATCH=<hex>`,
`ARM_MEMWATCHRD=<hex>[,size]`,
`ARM_MEMWATCHRANGE=<hex>,<size>`, `ARM_STRICT=1`,
`HLE_PERFMAP_FILE=<pfad>`,
`HLE_PERF=1` (zählt Gast-Bloecke und meldet beim Prozessende
`[perf] N blocks in M ms (R/s)`; Format von `tools/g3ds/runner.py`),
`HLE_PICA_DIAG=1` (PICA-Register-Histogramm je Liste inkl. Kanal-Spruengen,
Rohdump nach `scratch/pica/list_<addr>_<size>.bin`),
`HLE_PICA_TARGET=1` (jede Aenderung des PICA-Farbziels 0x11D/0x11E/0x117
einmal als `[pica] target ...` melden),
`HLE_PICA_LOG=<n>` (erste n Draws mit Attributbasis, Textur, Vertex-Programm
und Farbziel),
`HLE_GSPQ_LOG=1` (GX-Transfers: DisplayTransfer/TextureCopy mit Quelle, Ziel,
Flags und Groesse sowie MemoryFill-Bereiche),
`HLE_VRAM_DUMP=<pfad>` (VRAM 0x1F000000..0x1F5FFFFF am Laufende roh sichern),
`HLE_STALLDUMP=1` schreibt Thread-Dumps nur noch bei Stillstand (Gast-Zaehler unveraendert); `[gpu] list`/`[gspq] FlushCacheRegions` nur noch mit `HLE_LOG`. `HLE_WSTAT=1` (meldet DSP-Interrupt-Zustellungen > 10 ms nach dem DSP-Frame und Aufwachverzoegerungen wartender Threads > 10 ms nach dem DSP-Signal, je mit Zeitstempel; nur lesend), `HLE_YSTAT=1` (Scheduler-Statistik: Thread-Wechsel, Leerlaufzeit und je
Gast-Thread die Zeit in run/rdy/sync/arb/slp; je ~1 s ein Block
`[ystat]`),
`HLE_STALLDUMP=1` (bei jedem 300. Host-Frame die letzten 12 Bloecke je
Gast-Thread auf stderr, um Haenger ohne IPC zu lokalisieren),
`HLE_Y2R_LOG=1` (jede `StartConversion` mit Zeitstempel/Format auf stderr;
zaehlt den Video-Framepfad ohne das langsame `HLE_LOG`),
`HLE_Y2R_DUMP=<dir>` (schreibt je `StartConversion` die vollstaendigen
Y/U/V-Eingabeebenen als `<dir>/y2r_NNNN_{Y,U,V}.bin`, so wie die
CDMA-Eingabe sie mit `transfer_unit`/`gap` liest, plus `meta.txt` mit
Adressen/Strides/Formaten; reine Diagnose, aendert keinen Gastzustand),
`HLE_TICK_LOG=1` (die ersten 200 `svcGetSystemTick`-Aufrufe mit Thread,
Block und LR), `HLE_SLEEP_LOG=1` (die ersten 200 `svcSleepThread`-Aufrufe),
`HLE_WAITTMO_LOG=1` (erschöpfte endliche Wartezeiten mit Thread/Block/LR),
`HLE_GTIME=1` (Abschlussbericht `[gtime]`: Wandzeit der PICA-Kommandolisten,
Anteil an der Laufzeit, Fragmente/Textursamples/Lighting/Farbziel-Zugriffe
sowie parallele und serielle Dreieckszeilen des Software-Rasterizers; im
Hardware-Pfad zusaetzlich `texup`/`texdec_ms` und alle 5 s eine Zeile
`[texcache]` mit Uploads/s, Teil-Uploads (`teil=`, nur geaenderte
Kachelzeilen) und Dekodierzeit; alle 20 000 Draws eine Zeile
`[vshade]`: Draw-Positionen, davon gerechnete eindeutige Vertices und wie
viele davon parallel liefen, `vs_ms` Wandzeit des Vertex-Shadings im
GX-Worker und `warten_ms` davon auf den Raster-Pool, alles kumuliert;
Achtung: die Zeitmessung je Draw/Dreieck kostet selbst spuerbar, fps mit
`HLE_GTIME` nicht vergleichen),
`HLE_GXSTAT=1` (alle 5 s `[gxstat]`: Gast-Frames, Wandzeit des GX-Workers in
GX-Befehlen und dazwischen, je Gast-Frame die Befehlszeit und die
CPU-Zyklen des Worker-Threads (`QueryThreadCycleTime`), dazu `sperre_ms`
(Warten auf `hw_lock`, Summe aller Threads: GX-Worker, Fenster, Gast) und `rueck_ms`
(Warten auf die GPU beim Ruecklesen eines Ziels per Map; seit Arbeitspaket
10 nur noch, wenn ein Verbraucher die Bytes braucht, auch ausserhalb des
GX-Workers, z. B. Gastcode per Seitenschutz); zusaetzlich
`[present]` wie bei `HLE_GTIME`. Viel `busy_ms` bei normalen Zyklen je
Frame heisst: der Worker wartet. Gemessen nur je
GX-Befehl, praktisch ohne eigene Kosten; die Zyklen haengen kaum an
fremder Last und eignen sich fuer A/B-Vergleiche von CPU-Optimierungen),
`HLE_RBTRACE=1` (Arbeitspaket 10, alle 5 s `[rbtrace]`: Zahl der
veroeffentlichten GPU-Ergebnisse, davon ohne Lesen verworfen (MemoryFill
ueberschreibt sie ganz), noch offene, dazu (Folgeschritt) `gpu_transfer`
(DisplayTransfers, die selbst veroeffentlicht statt gerechnet wurden),
`gpu_textur` (Texturzeilen aus der GPU-Kopie eines ausstehenden Ziels bzw.,
seit Arbeitspaket 13, eines verzoegerten DisplayTransfers) und
`gestutzt` (MemoryFill ueber Anfang/Ende eines Ergebnisses ohne Lesen); je
Anlass des Ruecklesens die Zahl,
`warten_ms` auf die GPU und `abstand_us` seit der Veroeffentlichung. Anlaesse:
`transfer_quelle`/`transfer_ziel`, `textur`, `memfill`, `dma_*`, `datei_*`,
`ziel_laden`, `liste`, `anzeige`, `bild` (CPU-Bild in main.c, z. B. fuer
Screenshots), `sw_pfad`, ...; Zugriffe ueber den
Seitenschutz als `zugriff:<Funktion>` (Symbol per dbghelp aus der PDB neben
port.exe, z. B. Gastcode). Zeigt, wer die Bytes eines Renderziels wirklich
braucht; siehe docs/GAME_NOTES.md "Ruecklesen bei Bedarf"),
`HLE_FTRACE=<datei>` (Zeitleiste im Speicher, beim Beenden als Text
`<qpc> <art> <arg>` nach `<datei>`, erste Zeile `freq <qpc-Frequenz>`; Arten:
1 Threadzustand (`arg` = Scheduler-Index << 8 | Zustand wie `ST_*` in
hle.c), 2 GX-Befehl eingereiht, 3/4 GX-Befehl Anfang/Ende (`arg` =
Befehls-Id 0 DMA, 1 Liste, 2 Fill, 3 Transfer, 4 Copy), 5 GSP-Interrupt
zugestellt (Id), 6 VBlank (`arg` 1 = neues Gast-Bild). Ring mit 2^21
Eintraegen (die letzten ~1-2 min). Zeigt z. B., welcher Teil eines
Gast-Frames im GX-Worker liegt und wie knapp die Arbeit vor dem VBlank
fertig wird; siehe docs/GAME_NOTES.md "Performance 3D-Dialog"),
`HLE_RASTER_THREADS=<n>` (Worker-Threads fuer das parallele Rasterisieren
grosser Dreiecke und das Vertex-Shading grosser Draws; Standard 3, `0` =
seriell und pixelgleich).
`HLE_STALLDUMP=1` (bei jedem 300. Host-Frame die letzten 12 Bloecke, den
letzten Registerstand (`r0`–`r12`, `sp`, `lr`), acht Woerter an `r0`/`r1`/`r12`
sowie 40 Stackwoerter je Gast-Thread auf stderr, um Haenger ohne IPC zu
lokalisieren; zusaetzlich prueft ein Scheduler-Waechter zweimal je Sekunde
die Staffelstab-Invarianten und meldet `[sched] VERLETZUNG` (verwaister
Warteeintrag; Thread bleibt bereit, waehrend der Leerlauf den Stab haelt)
sowie nach 2 s ohne Gast-Block den Zustand aller Threads),
`ARM_WATCH_DUMP="n,addr,size[,addr,size …]"` (beim n-ten `ARM_WATCH`-Treffer
bis zu vier Gastspeicherbereiche nach `out/watchdump_<addr>.bin` und alle
Register nach `out/watchdump_regs.txt`; ab dann schreibt derselbe Gast-Thread
je Blockanfang `pc r0–r14 NZCV` nach `out/btrace.txt`,
`ARM_BTRACE_MAX=<n>` Bloecke, Standard 40000).

## Co-Simulation gegen Unicorn (`tools/cosim/`)

Findet Recompiler-Fehler in echtem Spielcode: Speicherabbild und Blockspur des
Ports an einem Funktionseinstieg, dieselbe Ausfuehrung in Unicorn auf den
Originalbytes, Vergleich Block fuer Block (pc, Register, Flags; Versatz durch
inline uebernommene Bloecke wird toleriert).

```powershell
$env:W="0x17A6A0"; $env:N="64"; $env:START="17A6A0"; bash tools/cosim/lockstep_run.sh
```

* `replay.py <dumpdir>`: einen Aufruf ab dem Abbild in Unicorn nachrechnen
  (Ende an der echten Ruecksprungadresse; meldet den hoechsten Lesezugriff ab
  `r1`).
* `lockstep.py <dumpdir> <btrace>`: erste Abweichung Port/Unicorn.
* `moflex.py <datei.moflex>`: unabhaengiger MOFLEX-Parser (Bloecke, Teilpakete,
  Bildgroessen je Stream).

Grenzen: Unicorn fuehrt keine SVCs aus (Lauf endet am ersten `svc`/IPC-Puffer
im TLS); Abweichungen an Speicher, den andere Gast-Threads gleichzeitig
aendern (Locks), sind keine Recompiler-Fehler.

## Assets

`tools/xfsatool/` (Level-5-ARC0/XPCK; Fremdwerkzeug ohne Lizenzangabe, nur
lokal, per `.gitignore` nicht im Repo), `tools/list_xpck.py`,
`tools/scan_xpck.py`, `tools/scan_pvb.py`, `core/tools/fa_index.py`,
`tools/imgc_check.py`, Test `tools/test_imgc_c.py`, PICA-Test `core/tools/test_pica_c.py`
(`--bench` misst zusaetzlich den Software-Rasterizer: 2000 texturierte
Dreiecke auf 400x240, siehe `docs/GAME_NOTES.md`).

## Hardware-Renderer (D3D11, M9)

`core/tests/hw_test.py` baut `core/tests/hw_selftest.c` mit dem Software-Rasterizer
(`core/runtime/gpu/gpu.c`) und dem D3D11-Pfad (`core/runtime/gpu/hw_d3d11.c`) und
rendert dieselben synthetischen PICA-Kommandolisten einmal je Pfad:
konstante und vertexgefaerbte Dreiecke, Viewport, Scissor (Include),
Tiefentest mit Tiefen-Rueckschreiben, RGBA8 und RGB565, Texturen/TEV,
Output-Merger, Stencil, Fog sowie Fragment-Lighting (Szenen L0..L5: Figuren-
Konfiguration TEV 0x03210321 + D16 + config1 0xFF7FFFFF, LUTs D0/D1/RR/RG/RB
mit Distanz, Spot + Fresnel-Alpha, NormalMap + Schatten, TangentMap + CP,
Blend Max/DstAlpha mit ueberlappenden Dreiecken im selben Batch). Verglichen
werden die Gast-Framebuffer pixelweise; Toleranz max. 1 LSB je Kanal
(Lighting-Szenen 2 LSB, Begruendung bei `g_tol`), Kantenpixel
(Top-Left-/Subpixel-Regel) werden gezaehlt und je Szene begrenzt. Szenen
X0..X2 (Befunde des M9-Bildvergleichs) laufen ohne Toleranz: drei
gestapelte Alpha-Ebenen (PICA-Ganzzahlrundung), Kanten auf halben Pixeln
(1/16-Einrasten) und das 2:1-Dialog-Composite (240x400, Textur 512x1024,
jede Pixelmitte auf einer Texelgrenze; X2 prueft die exakte Texelwahl und
schlaegt nur auf echter GPU ohne den Fix fehl, WARP interpoliert exakt).
"Transfer-Textur" (Arbeitspaket 13): Textur ueber einem verzoegerten
DisplayTransfer (Formate, Mittelung, Flip, Textur ueber Ziel und Transfer)
gegen den synchronen Ablauf, bitgleich und ohne Ruecklesen.

```powershell
python core/tests/hw_test.py          # D3D11-Hardware, Fallback WARP
python core/tests/hw_test.py --warp   # erzwingt WARP
```

Seit M17 ist der Hardware-Pfad im Port Standard; `port.exe ...
--renderer soft` waehlt den Software-Rasterizer (Referenz, bitgleich wie
bisher). Werkzeuge, die vom Renderer abhaengen, waehlen ihn ausdruecklich:
`tools/frontier.py`, `tools/cosim.py`, `tools/func_difftest.py` starten
mit `--renderer soft` (Ablaufvergleiche wie bisher), `tools/scene.py` mit
`--renderer hw` (Option `--renderer soft`), die C-Selbsttests nutzen den
Software-Pfad, `core/tests/hw_test.py` beide. Der Hardware-Pfad uebernimmt nur Rasterisierung und
Fragment-Pipeline (Vertex-/Geometry-Shader bleiben CPU; der VS rechnet je
Draw jeden Index nur einmal und verteilt grosse Draws auf den Raster-Pool); nicht unterstuetzte
Zustaende (W-Buffer, prozedurale Textur, Cube-/Shadow-/Projection-Texturen)
fallen je Draw auf den Software-Pfad zurueck. `HLE_GTIME=1` meldet alle 5 s
zusaetzlich `[hwtime]` (Listen, Draws, D3D-Batches, Flush-/Wartezeit,
`ovl` = Dreiecke in Schicht > 1 / gepruefte Dreiecke (Schichten bei
Shader-Blending, Arbeitspaket 12), `ziel_laden` = Laden eines Ziels aus dem Gast
(Anzahl/ms), `behalten` = Zielwechsel ohne Laden aus dem Zielcache,
`geloescht` = Teile (Farbe/Tiefe), die beim Laden per Clear statt Upload
entstanden) sowie `[present]` (Zeit der Bildausgabe unter `hw_lock`: `sperre_ms`, davon `present_ms`, laengster Einzelaufruf `max_ms`; haelt die Ausgabe die Sperre lange, wartet der GX-Worker, sichtbar als `sperre_ms` in `[hwtime]`; seit Arbeitspaket 12 gibt Present die Sperre frei, solange es warten muesste, gemeldet wird nur die gehaltene Zeit).

## Referenz

* `tools/azahar` – Azahar-Quellcode (Submodul, **nur lesen**).
* `tools/trace/azahar/` + `patches/azahar-trace.patch` – Trace-Hook für
  Referenzläufe; Ergebnis in `reports/azahar_trace.txt`.
