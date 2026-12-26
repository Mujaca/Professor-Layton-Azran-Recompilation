# ROADMAP

> Ziel und Meilensteine ändert **nur der Mensch**. Agenten tragen nur den
> gemessenen Stand in die Tabelle „Frontier-Verlauf“ ein.

## Ziel

*Professor Layton and the Azran Legacy* (EUR) läuft als **rein statisch
recompilierte** native PC-Anwendung: eigener Recompiler, eigene Runtime
(Kernel, Services, GPU, Audio, Input). Azahar dient nur als Referenz zum Lesen
und Vergleichen.

## Messgröße: Frontier

`python tools/frontier.py` baut nichts. Es startet `out/port.exe` im
**natürlichen Boot** (unveränderter Einstieg `0x00100000`, keine
Verhaltens-Schalter), vergleicht die Dienst- und Ereignisfolge mit der
Azahar-Referenz (`reports/azahar_trace.txt`) und meldet:

* `services`: wie viele Dienste der Referenzfolge in richtiger Reihenfolge
  erreicht werden (aktuell 10 in der Referenz),
* `first_divergence`: das erste fehlende bzw. abweichende Ereignis,
* `milestones`: welche der folgenden Meilensteine im Log belegt sind,
* `workarounds`: Anzahl der aktiven Code-Patches (soll sinken).

## Meilensteine (in dieser Reihenfolge)

| # | Meilenstein | Beleg im Log |
|---|---|---|
| M1 | Alle 10 Referenzdienste werden natürlich geöffnet | `services == 10` |
| M2 | Spiel ruft selbst `gsp::Gpu SetBufferSwap` mit eigenem Framebuffer | `[gsp] SetBufferSwap` ohne Host-Eingriff |
| M3 | Spiel schickt selbst eine nicht leere PICA-Liste (`SetCommandList`/`0x000C`) | `[gpu] list ... draws>0` |
| M4 | Erster vom Spiel gerenderter Frame ist nicht einfarbig | `tools/frontier.py --shot` |
| M5 | PICA-Vertex-Shader + TEV: Titelbildschirm erkennbar | Sichtvergleich mit `reports/azahar_topscreen.png` |
| M6 | Input (hid), Menü bedienbar, Spielstart | manueller Test |
| M7 | Audio (DSP/BCSTM), Video (MOFLEX), Saves | manueller Test |
| M8 | `tools/workarounds/code_patches.json` ist leer | `workarounds == 0` |
| M9 | Hardware-Renderer: PICA-Kommandolisten werden in eine native Grafik-API (D3D11/Vulkan/OpenGL) übersetzt (Details: `docs/IDEAS.md`). Frühestens nach M4/M5, darf parallel zu M6–M8 laufen | Bildvergleich Software- gegen Hardware-Pfad auf denselben Gast-Frames |
| M10 | Ton klingt korrekt: Titelmusik ohne Aussetzer und Verzerrung | Hörtest + Vergleich mit einer Azahar-Aufnahme derselben Szene |
| M11 | Neues Spiel startet: Namenseingabe → erste Spielszene | Screenshots aus dem natürlichen Boot (nur echte Host-Eingabe) |
| M12 | Titel und Hauptmenü laufen mit ≥ 30 fps (Gast-Frames) | fps-Anzeige im Fenstertitel bzw. `[port] gast=`-Log |
| M13 | Bild flackert nicht: jeder angezeigte Frame ist vollständig (kein Wechsel zwischen halbfertigen/alten Puffern) | Sichttest im Fenster + Frame-Folge ohne Ausreißer |
| M14 | Erstes Rätsel spielbar: Eingabe, Lösung, Speichern | manueller Test + Speicherstand lädt erneut |
| M15 | Filme farbtreu: Logo- und Intro-Filme (MOFLEX/Mobiclip) stimmen mit einer unabhängigen Dekodierung überein | mittlere Abweichung < 3 je Kanal gegen FFmpeg-Referenzframes, keine Blockstreifen |
| M16 | Soundeffekte und Spielstand: Effekte bei Eingaben hörbar, Speichern und erneutes Laden funktionieren (konkretisiert M7) | Effekt-Quellen im `HLE_AUDIO_LOG` aktiv + Hörtest; Speicherstand überlebt Neustart |
| M17 | Hardware-Renderer als Standard: Bilder bleiben auf der GPU, Ausgabe über D3D-Swapchain, wählbare höhere interne Auflösung; Software-Pfad bleibt Referenz | Bildvergleich SW/HW besteht (siehe M18), Gast-fps HW ≥ SW, Sichttest |
| M18 | Reproduzierbare Testläufe: Eingaben an Gastzeit statt Host-Frames gekoppelt, zwei Läufe liefern dieselben Gast-Frames | zwei Läufe → identische Bildfolge (Grundlage für M9-/M15-Vergleiche und A/B-Messungen) |

Ab M4 sind Bildvergleiche zulässig, vorher nicht.

## Stand und nächste Arbeitspakete (Stand 2026-12-02, master e21e42e)

| # | Stand | Beleg |
|---|---|---|
| M1–M5, M8 | erreicht | Frontier 10/10, 0 Patches, Titel |
| M6 | erreicht | Menü, Touch, Namenseingabe, Rätsel-Eingabe (Nutzer) |
| M7 | erreicht | Ton, Filme, Speichern/Laden, Soundeffekte |
| M9 | erreicht | Nutzer-Entscheid 2026-11-26 nach Bildvergleich; `--renderer hw` läuft; Bildvergleich (`tools/rendercmp.py`, 2026-11-26, m9-compare): froenborg 89 Bilder oben MAD 0,60, max 0,03 % Pixel > 8, 0 Cluster; unten MAD 0,002; Rätsel-Lauf 150 Bilder oben MAD 0,48, Cluster > 32 nur Titelkarte (max 286 px) und Luftschiff (max 353 px) - Texelgrenzen-Gleichstände, SW-Rundung (docs/GAME_NOTES.md) |
| M10 | erreicht | Aussetzer, Hänger und Echtzeit gelöst; Nutzer-Entscheid 2026-11-26: Hörtest („sauber“) genügt als Abnahme, Azahar-Aufnahme entfällt |
| M11 | erreicht | Namenseingabe → Eröffnungsszene (`--press`-Folge in `docs/GAME_NOTES.md`) |
| M12 | erreicht | 2026-11-26, master 7b1cf2f, `--renderer hw`, Echtzeit, 2 Läufe: Titel (g2100–2700) und Slot-Menü (ab g2900) je 59,8–60,0 Gast-fps (`[port] gast=` je 300 Host-Frames); 3D-Dialog Froenborg 30 Gast-fps |
| M13 | erreicht | Sichttest Nutzer (Doppelpufferung) |
| M14 | erreicht | Nutzer: erstes Rätsel gespielt, gespeichert, „Continue“ lädt in Froenborg |
| M15 | erreicht | Logo gegen FFmpeg mittlere Abweichung 0,91; übrige Filme: Nutzer-Sichttest 2026-11-26 ohne Farbfehler, als Abnahme bestätigt |
| M16 | erreicht | Speichern/Laden („Continue“) und Soundeffekte vom Nutzer bestätigt |
| M17 | erreicht | Nutzer-Sichttest 2026-11-26 (x3: Einbruch im 3D-Dialog bemerkt, als Arbeitspaket 8 Performance festgehalten); 2026-11-26, Branch m17-hw-default (in master 3d2b643): HW-Renderer Standard (`--renderer soft` = Referenz); Bilder per GPU-DisplayTransfer aus Oberflaechen in interner Aufloesung, Ausgabe je Fenster ueber D3D11-Swapchain, `--scale 1..4` / `[display] scale`. Bildvergleich: native Bilder bei Skala 1, 2 und 3 bitgleich zu master (froenborg 89/89), M9-Werte damit unveraendert (oben MAD 0,60 / Raetsel 0,48). Gast-fps Echtzeit HW / SW: Titel 59,7-59,8 / 12,0; Slot-Menue 29,9 / 19,9; 3D-Dialog 28,0-29,9 (Skala 2: 21,6-23,6, Skala 3: 21,0-22,1) / 4,3; Raetsel 001 (g7000-8300) 54,6 (Skala 2: 49,7) / 12,3 |
| M18 | erreicht | `port.exe --deterministic` (virtuelle Zeit, VBlank im Gleichschritt); `tools/scene.py froenborg raetsel1 --repro`: je 89/89 Bilder gleich (alle 50 Gast-Frames bis g4450), hw und soft gleiche VBlank→Gast-Frame-Folge |

1. ~~Bildrate Titel/Hauptmenü~~ (M12 erreicht: 60 Gast-fps).
2. ~~Bildvergleich SW gegen HW~~ (M9 erreicht: drei HW-Fehler behoben,
   Restunterschiede an Texelgrenzen-Gleichständen).
3. ~~HW-Renderer als Standard~~ (M17 erreicht): Bilder auf der GPU, D3D-Ausgabe,
   höhere interne Auflösung.
4. Offen, niedrige Priorität: seltener Hänger in Rätsel 001 (Nutzer meldet
   beim Spielen), Speicherpfad mit echter Titel-ID.
   Stand 2026-11-30: beide weiter offen. Ebenfalls offen (aus dem
   Daily-Puzzle-Download ohne Netz, 8caeef1, in master a2984da): cecd:u
   `OpenAndRead` und ac `GetLastErrorCode` nicht umgesetzt; der ac:u-Fehlercode
   `0xE0A09D2E` ist eine Annahme (docs/WORKAROUNDS.md, `ac_command`).
5. **Modding** (vom Nutzer aufgenommen 2026-11-26, noch kein Meilenstein):
   A. RomFS-Overlay `mods/<name>/romfs/` (Texte, Grafiken, Ton, Filme);
   B. Lua-Skripte (Frame-/Eingabe-Callbacks, Gastspeicher lesen/schreiben,
   Overlay-Zeichnen); C. Funktions-Hooks ueber Recompiler-Einstiegspruefung.
   Mods standardmaessig aus; Gate, Frontier und Vergleiche laufen ohne Mods;
   Schnittstelle generisch, keine Spieladressen in der Runtime.
   Stand 2026-11-26 (in master): Stufe A umgesetzt (RomFS-Overlay,
   Archiv-Overlay mit unkomprimierter Dateitabelle, `tools/modkit.py`,
   Test-Mod aendert die erste Dialogzeile sichtbar; Nachweis in
   docs/MODDING.md, "Stand Stufe A"). Stufe B (Lua ohne `draw`) umgesetzt:
   Lua 5.4.7 in `third_party/lua`, `runtime/modding/lua_host.c`, Sandbox,
   API `on_load/on_frame/mem/input/host/guest/log`, Beispiel-Mods in
   `mods-examples/`; deterministischer Nachweis (lesender Mod bildgleich,
   `input.set` == `--press`) in docs/MODDING.md, "Stand Stufe B".
   Stand 2026-11-30 (in master, Merge 3fd302a): Stufe C umgesetzt
   (Hook-Pruefung am Anfang jeder uebersetzten Funktion,
   `hook.before/after/replace` mit `regs`; ohne Mods froenborg 89/89
   bitgleich zu master, Kosten in docs/MODDING.md, "Stand Stufe C");
   Eintrittsbedingung `hook.*(addr, fn, when)`, in C geprueft (dff8c88).
   Beispiel-Mod `mods-examples/magnifier-mouse` (Lupe folgt der Maus,
   dca16d4; Esc tippt "Back to Map", ab9c48e). Release v0.2.0 (6fc5f53)
   enthaelt Stufe C. Offen: `draw.*` (Overlay-Zeichnen), Texturersatz /
   scharfe Schrift, laengere Texte und neue Archiv-Eintraege (Stufe A2).
   QoL-Ideen (als Beispiel-Mods, nicht in der Runtime):
   - Lupenmodus: Lupe folgt dem Mauszeiger, Klick untersucht; eigener
     Cursor nur in diesem Modus (braucht Spielzustand -> Lua, Stufe B).
   - Scharfe Schrift: Texturersatz (Textur am Inhalt erkennen, durch
     hochaufgeloeste ersetzen) als Mod-Stufe; die Dialogschrift wird direkt
     auf den Bildschirm gezeichnet (kein Zwischenbild), Ersatz greift also.
6. **Builder-Paket fuer Endnutzer** (vom Nutzer aufgenommen 2026-11-26):
   ein Download (ZIP mit kleinem Starter), der Python (Embeddable), die
   Build-Abhaengigkeiten (pyctr, capstone, ziglang) und die Quellen buendelt;
   Nutzer waehlt seinen entschluesselten Dump, der Builder prueft ihn und
   baut port.exe ohne weitere Installation oder Downloads. Enthaelt keine
   Spielinhalte; Lizenztexte der gebuendelten Teile liegen bei. Bau des
   Pakets reproduzierbar (Skript, spaeter GitHub-Release per CI).
   **Stand 2026-11-27** (Branch builder): `tools/make_builder.py`,
   `tools/builder.py`, Starter `tools/starter/` (docs/TOOLS.md
   "Builder-Paket"). End-to-End nur mit Stand-in (lokales Python 3.10.6 +
   installierte Pakete statt Downloads): ZIP 110 MiB, Bau aus dem Dump
   ~8,5 min (kalter zig-Cache), port.exe startet aus `game/out/`.
   **Erledigt, in master** (Merge f50cc79, 2026-11-27): Artefakte mit
   SHA-256 in `tools/make_builder.py` festgelegt (4fc4e96; `--fetch` laedt
   fehlende nach und prueft sie); CI `.github/workflows/release-builder.yml`
   baut das Paket bei Tags `v*` und haengt es an ein GitHub-Release
   (fc9c073). Releases: v0.1.0 (fc9c073, erstes), v0.2.0 (6fc5f53), v0.2.1
   (ab9c48e). Nutzer hat den Builder erfolgreich getestet. Offen:
   `LaytonBuilder.exe` ist nicht signiert.
7. **Ruhiger Standardstart** (nach M17): Debug-Overlay/fps im Titel nur mit
   `--debug` bzw. `[debug] overlay = 1` (Teil des M17-Branches); port.exe
   ohne Konsole (`--console` bzw. `[debug] console = 1` zeigt sie);
   Konsolenausgabe immer zusaetzlich in `out/logs/port-<Zeit>.log`, die
   letzten 10 bleiben. Tools (check, frontier, scene.py) muessen weiter die
   Ausgabe lesen koennen. **Umgesetzt 2026-11-26** (docs/FRONTEND.md
   "Konsole und Logdatei"); dazu `--fps` (nur Gast-fps).
8. **Performance** (vom Nutzer aufgenommen 2026-11-26 nach dem M17-Sichttest):
   3D-Dialog Froenborg faellt bei interner Aufloesung x2/x3 auf ~21-24
   Gast-fps (x1: 28-30, Spiel begrenzt auf 30); sichtbar mit `--fps`.
   Bekannt: GPU-Worker nur ~66 % ausgelastet (Ursache offen: CPU-Seite,
   zweiter Zeichendurchgang, Synchronisation?); exaktes Shader-Blending
   kostet ~1 Gast-fps (Snapshot-Kopien serialisieren die GPU, vier
   allgemeine Alternativen gemessen und verworfen, docs/GAME_NOTES.md).
   Vorgehen: erst profilieren (`[hwtime]`, Host-Profiler), dann je Ursache
   ein Experiment; Bildvergleich (M9-Werte) darf sich nicht verschlechtern.
   Zielwerte legt der Mensch fest.
   Stand 2026-11-30 (in master, Merge 485295d; e706ee4, ff94e6b, a4c6594,
   f286d96): Ursache ist die serielle GX-Arbeit je
   Gast-Frame (master ~31-38 ms gegen die 33,3-ms-Schwelle -> bei
   Fremdlast/Texturfilter 3 statt 2 VBlanks), nicht die GPU (26-45 %).
   Behoben: Clipping-Schnellweg, Zielcache, Kachel-Schnellwege beim
   Laden/Rueckschreiben, keine Oberflaechen-Pflege fuer Zwischenziele,
   schnelles MemoryFill; GX-Zeit je Gast-Frame (deterministisch, Skala 3)
   ~34-39 -> 27,2 ms. Echtzeit 3D-Dialog perf/master: Skala 1 29,9/29,9,
   Skala 2 29,9/29,2, Skala 3 29,9/27,0-29,6, Skala 3 + xbrz 29,9/19,9.
   Native Bilder bitgleich (froenborg 89/89 bei Skala 1, 3, 3+xbrz, auch
   hd-Bilder; Software-Renderer 89/89), M9-Werte unveraendert.
   Details/Messungen: docs/GAME_NOTES.md "Performance 3D-Dialog".
   Diagnose: `HLE_GXSTAT`, `HLE_FTRACE` (docs/TOOLS.md). Beobachtung, nicht
   geaendert: der P3D-Interrupt kommt ~1 ms bevor das Ergebnis im
   Gastspeicher steht (docs/GAME_NOTES.md).
   Nachtrag 2026-11-30 (ab9c48e, Release v0.2.1): Einbrueche auf 3-6
   Gast-fps mit `--fps`/`--debug` kamen von GDI (`GetDC`) auf dem
   Swapchain-Puffer, das `hw_lock` ~12 ms je Bildausgabe hielt;
   Statuszeilen jetzt als Textur, Sperrzeit je 5 s mit `--fps` bei Skala 3
   ~3600 -> ~20 ms (docs/FRONTEND.md). 058b985: `HLE_GXSTAT` meldet
   zusaetzlich `sperre_ms`/`rueck_ms` und `[present]`.
   Weitere gelegentliche Einbrueche (Messung 2026-11-30, RTX 5070 Ti,
   20 min mit `HLE_GXSTAT` und nvidia-smi je Sekunde): beide Einbrueche
   folgen direkt auf einen Wechsel der GPU-Leistungsstufe (P0/P3/P5),
   `rueck_ms` 2-3 s je 5 s; ohne Stufenwechsel normal. Ursache: der
   GX-Worker liest nach jeder Liste synchron zurueck (Map wartet auf die
   GPU) und reicht jeden Stillstand des Treibers ans Spiel weiter; auch
   ohne Einbruch ~16 % Wartezeit. Abhilfe beim Nutzer: Treiber-Energiemodus
   "Maximale Leistung bevorzugen" fuer port.exe. Moegliche Folgearbeit
   (nicht begonnen): Ruecklesen nur bei Bedarf bzw. asynchron, bitgleich.
9. **Texturfilter der internen Aufloesung** (in master, 2026-11-27): `--texture-filter none|linear|xbrz` / `[display]
   texture_filter`, Standard `none`; nur Anzeige, native Bilder bitgleich
   (froenborg 89/89 bei Skala 1 und Skala 3 mit xbrz). Details und
   Kosten: docs/FRONTEND.md "Texturfilter", docs/GAME_NOTES.md
   "Texturfilter". Sichttest Nutzer 2026-11-27: gemergt, Standard bleibt
   `none`; xbrz glaettet Pixelgrafik gut, wirkt auf der (schon geglaetteten)
   Schrift unruhig.
10. **Ruecklesen ohne synchrones Warten und P3D-Zeitpunkt** (vom Nutzer
    aufgenommen 2026-11-30, Folge aus Arbeitspaket 8): Der GX-Worker liest
    nach jeder Kommandoliste synchron von der GPU zurueck (Map wartet) -
    ~16 % Wartezeit im Normalbetrieb, Einbrueche bei Wechseln der
    GPU-Leistungsstufe. Ruecklesen nur, wenn Gast oder CPU-Pfad die Bytes
    brauchen, bzw. asynchron. Dazu: der P3D-Interrupt einer Liste kommt
    ~1 ms bevor ihr Ergebnis im Gastspeicher steht (Korrektheit). Native
    Bilder muessen bitgleich zu master bleiben; Wartezeit (`rueck_ms`) und
    Gast-fps vorher/nachher messen. Zielwerte legt der Mensch fest.
    Stand 2026-11-30 (in master, Merge 7d908ef, Review-Fixes a180e63): umgesetzt.
    Listenende und P3D veroeffentlichen nur (GPU-Kopie in Staging,
    Seitenschutz auf den Gastbytes), gelesen wird beim ersten Zugriff
    (gemeldete Verbraucher oder Zugriffsverletzung, Vorbild Azahars
    RasterizerCachedMemory/FlushRegion); MemoryFill ueber ein ganzes Ziel
    verwirft ohne Lesen; P3D erst nach dem Veroeffentlichen. Messung: im
    3D-Dialog brauchte nur der CPU-DisplayTransfer das Bildschirmziel und
    eine ueberlappende Textur das Figurenziel, Gastcode las nie ein Ziel.
    Native Bilder bitgleich zu master (froenborg 89/89 Skala 1 und 3, hd,
    Software-Renderer, Raetsel-Lauf), M9-Werte damit unveraendert,
    `--repro` gleich. Echtzeit 3D-Dialog `rueck_ms` je 5 s Skala 1
    351-539 -> 136-154, Skala 3 582-599 -> 335-364, GX je Gast-Frame
    -2,5 bis -5 ms, Gast-fps 29,9 wie master. Rest-Wartezeit:
    DisplayTransfer und Textur je Halbbild (docs/GAME_NOTES.md "Ruecklesen
    bei Bedarf"); Einbrueche durch Leistungsstufenwechsel hier nicht gezielt
    reproduziert.
    Folgeschritt (vom Nutzer gewaehlt 2026-11-30): die zwei verbliebenen
    Wartestellen je Halbbild (CPU-DisplayTransfer auf dem Bildschirmziel,
    Textur ueber dem Figurenziel) ohne synchrones Ruecklesen bedienen.
    Stand 2026-11-30 (in master, Merge 3223bd8, Review-Fixes 66064ff): umgesetzt. Der
    DisplayTransfer aus einem ausstehenden Ziel wird selbst veroeffentlicht
    (GPU-Kopie der Quelle, gerechnet erst beim Lesen mit demselben Kern),
    Texturen ueber einem ausstehenden Ziel bekommen die Zeilen per Shader aus
    dessen GPU-Kopie, MemoryFill ueber Anfang/Ende stutzt statt zu lesen.
    Native Bilder bitgleich zu master (froenborg 89/89 Skala 1 und 3 inkl.
    hd, Software-Renderer, Raetsel-Lauf 150/150), M9-Werte unveraendert,
    `--repro` gleich. 3D-Dialog `rueck_ms` je 5 s Skala 1 126-135 -> 0,
    Skala 3 327-336 -> 0, GX je Gast-Frame -2 bis -4 ms, Gast-fps 29,9 wie
    master (docs/GAME_NOTES.md "Folgeschritt: Transfer und Textur ohne
    Ruecklesen"). Rest: eine Textur liest ~0,5x je Gast-Frame einen
    verzoegerten Transfer (ohne gemessenes Warten); Titel weiter
    TextureCopy/DMA.
11. **Weitere offene Themen** (Sammelliste 2026-11-30, nicht begonnen):
    scharfe Schrift per Texturersatz (Mod-Stufe, siehe 5), `draw.*` fuer
    Lua, RomFS-Mods mit laengeren Texten/neuen Archiv-Eintraegen,
    Laufzeit mit `-O2` bzw. schnellerer Shader-Interpreter (Rest aus 8),
    `LaytonBuilder.exe` signieren; dazu die offenen Punkte aus 4.
12. **GPU-Arbeit in Alpha-Ueberlagerungen senken** (vom Nutzer gewaehlt
    2026-11-30, Folge aus Arbeitspaket 8/10): Schiesspassage der
    Bostonius-Verfolgung (neue Szene `bostonius`) bei Skala 3 ~21 Gast-fps:
    je Gast-Frame 1000-1500 D3D-Batches, weil jedes ueberdeckende Dreieck mit
    Shader-Blending einen eigenen Batch samt Momentaufnahme erzwang; dazu
    wartete das Laden jedes (per MemoryFill geloeschten) Ziels per
    Map(WRITE) auf die GPU.
    Stand 2026-12-02 (in master, Merge 0364322, Review-Fix 9b68e82, v0.3.1): umgesetzt.
    Dreiecke in Schichten statt Batch je Ueberdeckung (je Pixel gleiche
    Reihenfolge, exakt), gleichfoermig gefuellte Ziele per Clear statt
    Upload, Present gibt `hw_lock` frei, solange es warten muesste.
    Festfunktions-Blending ist fuer SrcA/1-SrcA nicht bitgleich moeglich
    (verworfen, Begruendung docs/GAME_NOTES.md). Echtzeit Passage
    (g9100-10600) Gast-fps Mittel (Minimum je 5 s) master/Branch: Skala 1
    25,9 (18,2) / 29,9 (29,8), Skala 3 20,7 (13,6) / 29,8 (28,7).
    Native Bilder bitgleich zu master (froenborg, raetsel1 je Skala 1 und 3,
    Software-Renderer, Raetsel-Lauf 150/150, bostonius Skala 1 und 3);
    hd-Bilder bei Skala 3 an 10-16 Kantenpixeln je Bild anders (nur Anzeige).
    Offen (Review): Schichten nur nach nativer Abdeckung sind im internen
    Durchgang nicht immer in Reihenfolge; ein korrekter Versuch nach
    Abbildung auf native Pixel kostete die Bildrate (20 Gast-fps), noetig ist
    eine Abdeckung je interner Abtaststelle (docs/GAME_NOTES.md).
    Rest: Ruecklesen `textur` (Figurentextur reicht in einen verzoegerten
    DisplayTransfer), docs/GAME_NOTES.md "Alpha-Ueberlagerungen".
13. **GPU-Restarbeiten** (vom Nutzer beauftragt 2026-12-02, Folge aus
    Arbeitspaket 10/12): A. Schichtreihenfolge bei Skala > 1 (Abdeckung je
    interner Abtaststelle), B. restliche synchrone GPU-Wartestellen
    (`textur` in bostonius und im 3D-Dialog, TextureCopy/DMA im Titel).
    Stand 2026-12-02 (in master, Merge c0714ce): B umgesetzt fuer die Texturen: ein
    verzoegerter DisplayTransfer behaelt eine GPU-Kopie seiner Quelle, Texturen
    ueber seinem Ziel rechnen die Bytes im Shader (OvPS, Fenster B) statt
    zurueckzulesen. `textur` im 3D-Dialog 0 (vorher ~0,5x je Gast-Frame), in
    bostonius bis g10600 einmal n=4 (vorher ~100-190 je 5 s). Echtzeit
    master/B Gast-fps Mittel (Minimum je 5 s), `rueck_ms` je 5 s: bostonius
    Skala 3 29,9 (29,8) / 29,9 (29,8), 152 / 0,3 (ein weiterer master-Lauf
    24,8 (21,1) bei langsam antwortender GPU); bostonius Skala 1 28,8 (27,4) /
    29,9 (29,8), 288 / 0; 3D-Dialog Skala 3 28,0 (27,4) / 29,9 (29,8), 311 / 0;
    GX je Gast-Frame -0,3 bis -3,2 ms.
    Native und hd-Bilder bitgleich zu master (froenborg, raetsel1, titel je
    Skala 1 und 3, froenborg Skala 2, bostonius Skala 1, 2 und 3,
    Software-Renderer, Raetsel-Lauf 150/150), M9-Werte damit unveraendert.
    Titel (TextureCopy -> zwei DisplayTransfers -> Texturen): untersucht, ein
    verzoegerter TextureCopy verschiebt das Lesen nur; verworfen
    (docs/GAME_NOTES.md "GPU-Restarbeiten"). A umgesetzt und gegen eine
    Einzel-Draw-Referenz gepruefte hd-Bilder (froenborg/raetsel1 je 89/89
    statt 59/89), aber der GX-Worker braucht bei Skala 3 ~104 statt ~61
    MZyklen je Frame, Echtzeit bostonius Skala 3 ~21 statt ~30 Gast-fps:
    Abnahmeziel nicht erreichbar, Stand nur auf Branch `gpu-rest-hires`
    (nicht gemergt).
14. **Schnellere CPU-Laufzeit** (vom Nutzer beauftragt 2026-12-02; Teil aus
    11 "-O2 bzw. schnellerer Shader-Interpreter"): Stand 2026-12-02 (in master, Merge e21e42e). Profil: Gastcode + CPU-Helfer nur 7-11 % der aktiven
    CPU-Zeit (Gast-Threads in Echtzeit ~3 % eines Kerns), kritisch ist der
    GX-Worker (Vertex-Shading, Clipping, `hw_d3d11.c`). -O1 -> -O2 ist
    wirkungslos (`zig cc` uebersetzt beide als clang -O2, port.exe
    bytegleich bis auf Zeitstempel); build.py nennt jetzt -O2. Umgesetzt:
    VS-Interpreter fuer die Draw-Jobs vorab dekodiert und vierfach (SSE),
    bitgleich ausser NaN-Nutzlast bei zwei NaN-Operanden (war schon im
    Referenz-Interpreter compilerabhaengig); echte
    Programme x1,4-1,5. Echtzeit Skala 3 (je 3 Laeufe, Spiel begrenzt auf
    30): froenborg GX 25,0 -> 23,2 ms je Gast-Frame, CPU-Zeit 132 -> 115 %
    eines Kerns; bostonius GX 17,0 -> 16,8 ms, 83 -> 77 %. Native Bilder
    bitgleich (froenborg, raetsel1, bostonius Skala 1/3, titel,
    fixture-raetsel1 g7500, Software-Renderer), `--repro` 89/89.
    Details docs/GAME_NOTES.md "CPU-Laufzeit".

## Frontier-Verlauf

| Datum | Commit | services | erste Divergenz | Patches |
|---|---|---|---|---|
| 2026-11-24 | cleanup | 7/10 | y2r:u fehlt | 23 |
| 2026-11-24 | ipc-layouts | 7/10 | y2r:u fehlt | 23 |
| 2026-11-24 | recomp-bxret | 4/10 | ptm:u | 23 |
| 2026-11-24 | gsp: InterruptRelayQueue + GX 0x00-0x05 | 9/10 | boss:U | 23 |
| 2026-11-24 | kernel-sync | 9/10 | boss:U | 23 |
| 2026-11-24 | cfg-eur | 9/10 | boss:U | 22 |
| 2026-11-24 | workarounds | 9/10 | boss:U | 0 |
| 2026-11-24 | arbiter-apt (9 war Schein) | 3/10 | hid:USER | 0 |
| 2026-11-24 | romfs-lookup | 3/10 | hid:USER | 0 |
| 2026-11-24 | fs-session-init | 9/10 | boss:U | 0 |
| 2026-11-24 | review-faelschungen | 9/10 | boss:U | 0 |
| 2026-11-24 | pica-cmdlist | 3/10 | hid:USER | 0 |
| 2026-11-24 | pica-shader | 3/10 | hid:USER | 0 |
| 2026-11-24 | pica-raster-tev | 3/10 | hid:USER | 0 |
| 2026-11-24 | pica-texturen-blend | 3/10 | hid:USER | 0 |
| 2026-11-24 | pica-luecken | 3/10 | hid:USER | 0 |
| 2026-11-24 | pica-review-fixes | 9/10 | boss:U | 0 |
| 2026-11-24 | pica-lighting | 9/10 | boss:U | 0 |
| 2026-11-24 | pica-dphi-format | 9/10 | boss:U | 0 |
| 2026-11-24 | srv-namenslaenge | 9/10 | boss:U | 0 |
| 2026-11-24 | naechste-divergenz-1 | 9/10 | boss:U | 0 |
| 2026-11-24 | recomp-difftest | 9/10 | boss:U | 0 |
| 2026-11-24 | naechste-divergenz-2 | 10/10 | None | 0 |
| 2026-11-24 | recomp-kontrollfluss | 9/10 | boss:U | 0 |
| 2026-11-24 | ipc-folge-1 | 10/10 | None | 0 |
| 2026-11-24 | hid-shared-memory | 9/10 | boss:U | 0 |
| 2026-11-24 | bildausgabe | 9/10 | boss:U | 0 |
| 2026-11-24 | y2r-umwandlung | 9/10 | boss:U | 0 |
| 2026-11-24 | io-review-fixes | 10/10 | None | 0 |
| 2026-11-24 | audio-ausgabe | 10/10 | None | 0 |
| 2026-11-24 | speicherstand-archive | 10/10 | None | 0 |
| 2026-11-24 | io-review-fixes-2 | 10/10 | None | 0 |
| 2026-11-24 | m3-draws | 10/10 | None | 0 |
| 2026-11-24 | pica-lighting-fixes | 10/10 | None | 0 |
| 2026-11-24 | pica-geometry-shader | 10/10 | None | 0 |
| 2026-11-24 | recomp-vfp | 9/10 | boss:U | 0 |
| 2026-11-24 | exklusiv-monitor | 9/10 | boss:U | 0 |
| 2026-11-24 | pica-proctex-gas | 10/10 | None | 0 |
| 2026-11-24 | recomp-abdeckung | 10/10 | None | 0 |
| 2026-11-24 | recomp-fuzz-breit | 10/10 | None | 0 |
| 2026-11-24 | pica-performance | 10/10 | None | 0 |
| 2026-11-24 | frame-pacing | 10/10 | None | 0 |
| 2026-11-24 | m3-erster-draw | 10/10 | None | 0 |
| 2026-11-24 | ipc-folge-2 | 10/10 | None | 0 |
| 2026-11-24 | kernel-scheduler | 10/10 | None | 0 |
| 2026-11-24 | gpu-mmio-m3 | 10/10 | None | 0 |
| 2026-11-24 | pica-lighting-perf | 10/10 | None | 0 |
| 2026-11-24 | listen-flut | 10/10 | None | 0 |
| 2026-11-24 | pica-azahar-abgleich | 10/10 | None | 0 |
| 2026-11-24 | m3-gpu-2 | 10/10 | None | 0 |
| 2026-11-24 | m3-hang-dateilesen | 10/10 | None | 0 |
| 2026-11-24 | m3-erster-draw-2 | 10/10 | None | 0 |
| 2026-11-24 | listen-flut | 10/10 | None | 0 |
| 2026-11-24 | m3-erster-draw-3 | 10/10 | None | 0 |
| 2026-11-24 | ipc-folge-3 | 10/10 | None | 0 |
| 2026-11-24 | m3-hang-timing | 10/10 | None | 0 |
| 2026-11-24 | ringpuffer-wartestelle | 10/10 | None | 0 |
| 2026-11-24 | m3-demux-paketlaenge | 10/10 | None | 0 |
| 2026-11-24 | ringpuffer-wartestelle-2 | 10/10 | None | 0 |
| 2026-11-24 | m4-filmtextur | 10/10 | None | 0 |
| 2026-11-24 | m4-gl-init-cosim | 10/10 | None | 0 |
| 2026-11-24 | m3-intraframe-bedingung | 10/10 | None | 0 |
| 2026-11-24 | m3-intraframe-bedingung-2 | 10/10 | None | 0 |
| 2026-11-24 | m4-nach-film | 10/10 | None | 0 |
| 2026-11-24 | m4-zweite-wiedergabe | 10/10 | None | 0 |
| 2026-11-24 | m4-audio-stream | 10/10 | None | 0 |
| 2026-11-24 | m5-titel-eingabe | 10/10 | None | 0 |
| 2026-11-24 | ipc-folge-4 | 10/10 | None | 0 |
| 2026-11-24 | m4-draw-aufrufer | 10/10 | None | 0 |
| 2026-11-24 | m4-layer-registry | 10/10 | None | 0 |
| 2026-11-24 | m5-ablauf-hauptmenue | 10/10 | None | 0 |
| 2026-11-24 | recomp-performance | 10/10 | None | 0 |
| 2026-11-24 | listen-flut | 10/10 | None | 0 |
| 2026-11-24 | decoder-difftest | 10/10 | None | 0 |
| 2026-11-24 | cosim-unicorn | 10/10 | None | 0 |
| 2026-11-24 | recomp-fuzz-thumb | 10/10 | None | 0 |
| 2026-11-24 | recomp-abdeckung-2 | 10/10 | None | 0 |
| 2026-11-24 | cosim-sweep | 10/10 | None | 0 |
| 2026-11-24 | m4-szenenwechsel | 10/10 | None | 0 |
| 2026-11-24 | m5-bildqualitaet | 10/10 | None | 0 |
| 2026-11-25 | m9-hw-tev-texturen | 10/10 | None | 0 |
| 2026-11-25 | m10-dsp-abgleich | 10/10 | None | 0 |
| 2026-11-25 | m7-effekte-filmton | 10/10 | None | 0 |
| 2026-11-25 | m9-hw-blend-titel | 10/10 | None | 0 |
| 2026-11-25 | m9-hw-review-fixes | 10/10 | None | 0 |
| 2026-11-25 | m5-logo-farben | 10/10 | None | 0 |
| 2026-11-25 | m9-hw-restfehler | 10/10 | None | 0 |
| 2026-11-25 | m9-hw-texturcache | 10/10 | None | 0 |
| 2026-11-25 | scheduler-staffelstab | 10/10 | None | 0 |
| 2026-11-26 | m18-determinism | 10/10 | None | 0 |
| 2026-11-26 | m9-compare | 10/10 | None | 0 |
| 2026-11-26 | m17-hw-default | 10/10 | None | 0 |
| 2026-11-27 | texture-filter | 10/10 | None | 0 |
| 2026-11-27 | boss-service | 10/10 | None | 0 |
| 2026-12-02 | cpu-perf | 10/10 | None | 0 |
| 2026-12-26 | core-submodule | 10/10 | None | 0 |
