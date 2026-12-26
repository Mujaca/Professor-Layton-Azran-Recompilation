# GAME_NOTES - Spielbeobachtungen (unveraenderter Spielcode)

> Seit 2026-12-26 liegen Recompiler, Runtime und deren Tests im Submodul
> `core/`. Aeltere Pfade in diesem Dokument (`runtime/`, `tools/recomp/`,
> `tests/`, `third_party/`) sind relativ zu `core/` zu lesen.

Kurz halten. Nur belegte Beobachtungen aus Laeufen des natuerlichen Boots.

## Boot-Szenenfolge (Port, Host-Frames bei ~59,5 Hz)

| Zeit | Szene | Beleg |
|---|---|---|
| 0-10 s | Film-/Fade-Bild (grau, viele Farben); ein eigenes Level-5-Logo war nicht zu sehen | `scratch/m6b/evidence/film_10s.png` |
| 20-30 s | schwarz (Filmeende/Uebergang) | `scratch/m6b/runC_001200.bmp` |
| 40-110 s | gerenderte 3D-Szenen mit Fades (Kamera/Szene wechselt); 100-110 s blau-gruene Szene | `scratch/m6b/evidence/szene_50s.png`, `szene_100s.png` |
| ab ~110 s | **Titelbildschirm** (Logo-Band oben, Panel unten; je Lauf 110-120 s); Bildwerte nahe der Referenz: top mean (59,100,96) vs. `reports/azahar_topscreen.png` (56,92,88), bottom (17,103,89) vs. (14,80,69) | `scratch/m6b/evidence/titel_120s.png` |
| ab ~130 s | **Hauptmenue** (Buchseiten-Layout, vier Knoepfe unten), stabil bis 200 s | `scratch/m6b/evidence/hauptmenue_135s.png` |

Der Titel erscheint ohne Eingabe; die Gast-Framerate liegt in dieser Phase bei
~11 fps (Host ~60 Hz), die Szenen brauchen daher Wandzeit. Mit gehaltenem
Start/A bleibt der Titel stehen (Lauf `runB.log`, siehe unten).

## Eingabe

* **Touch auf dem unteren Screen** loest den Uebergang Titel -> Hauptmenue
  aus (`--press touch@7300:20`, Lauf `scratch/m6b/runC.log`: Titel bei 120 s,
  Uebergangsbild bei 125 s, Menue ab 130 s).
* **Start und A allein genuegen nicht** (Lauf `runB.log`):
  `start@7000:360` (6 s) und `a@7400:360` (6 s) halten den Titel bis 145 s
  unveraendert (top mean (59,100,96) identisch zum Titelframe).
* **Das Menue reagiert auf Touch**: `touch@8100:30:67:180` (zweiter Kasten
  von links in der unteren Knopfreihe) aendert danach den
  Seiteninhalt des unteren Screens dauerhaft (nur y 51..148 des unteren
  Screens, top unveraendert; 7461 Pixel heller, 5117 dunkler, also anderer
  Inhalt statt Fade). Beleg `scratch/m6b/evidence/menue_nach_touch_140s.png`
  gegen `hauptmenue_135s.png`, `scratch/m6b/evidence/menue_touch_diff.txt`.
* **Die uebrigen drei Kaesten (x=24/155/267, y=180) zeigen keine sichtbare
  Reaktion** (Lauf `runD.log`, je 30 Frames gedrueckt, Shots alle 5 s bis
  200 s: unterer Screen konstant mean (156,142,111);
  `scratch/m6b/evidence/knopfreihe.txt`).
* Der HID-Pfad ist in Ordnung, kein Workaround: `HLE_HID_LOG=1` zeigt bei
  gedrueckter Taste `state=00000001` und beim Touch
  `valid=1 pos=(67,180)`; das Spiel liest die Ringe (sonst waere keine
  Reaktion sichtbar). Layout/Takt gemaess `docs/REFERENCE.md` (HID) und
  Azahar `hid/hid.cpp`.

## Continue-Tipp im Titelmenue: Schwelle haengt an Gastzeit, nicht an Gast-Frames (2026-11-26, geklaert)

Befund: Das Titelmenue ist ab ~g1900 sichtbar, nimmt Tipps aber erst nach
einer festen *Gastzeit* an (VBlanks/Systemticks seit Boot, ~46 s), nicht nach
einer festen Zahl veroeffentlichter Gast-Frames. Im Echtzeitbetrieb liefen
alle gastsichtbaren Uhren (VBlank-Takt, DSP-Frames, svcGetSystemTick,
Deadlines) auf der Host-Wanduhr; die Gast-Frame-Nummer, bei der das Menue
reagiert, hing deshalb von der Host-Geschwindigkeit ab. Messung (Fixture
`froenborg`, ein Continue-Tipp, `scratch/m18/tap.py`):

| Lauf | Tipp | Wandzeit beim Tipp | Slot-Menue |
|---|---|---|---|
| Echtzeit, hw | g1900 | ~36 s | nein |
| Echtzeit, soft (langsamer) | g1900 | ~121 s | ja (g2000) |
| Echtzeit, hw | g2700 | ~50 s | ja (g2900) |
| `--deterministic`, hw und soft | g2400 / g2500 / g2700 | – | nein / ja / ja |

Im deterministischen Modus (virtuelle Zeit, `runtime/kernel/vclock.h`) ist
die Schwelle fest (zwischen g2400 und g2500) und fuer hw und soft gleich
(gleiche Zuordnung VBlank -> Gast-Frame in beiden Renderern). "Weitere Tipps
verzoegern den Wechsel" war derselbe Effekt: spaetere Tipps lagen einfach
hinter der Schwelle. `tools/scene.py` faehrt seitdem mit `--deterministic`
und tippt bei g2550 (`MENU`).

## Offen (Bildauffaelligkeit, keine Diagnose)

Die Seitenflaeche des Menues erscheint als sehr regelmaessiges Zellenraster
(Zellbreite ~22 px mit Randspalte). Ob das eine Textur (Papier/Kasten) oder
ein noch falsch gesampeltes/dekodiertes UI-Texturformat ist, ist nicht
geprueft; fuer den Beleg "Menue erreicht und bedienbar" ist es unerheblich.
## M3: keine Draws – Draw-Builder wird nie aufgerufen (2026-11-24)

**Befund:** Im natürlichen Boot schickt das Spiel 415 PICA-Listen in 40 s
(beide Bildschirme im Wechsel, u. a. `0x2286E820`, `0x228B5820`), aber keine
enthält `0x22E`/`0x22F`. Die Listen sind reine Zustandssets: Rasterizer
`0x040..0x06E`, Uniforms `0x290/0x291` (VS) und `0x2C0/0x2C1` (GS),
Attributformate `0x201..0x226` = 0, Default-Attribute `0x232..0x235` für
Index 0..11, Topologie `0x25E`, Farbziel `0x110..0x11E`, danach
`0x010 = 0x12345678` (Finalize/P3D). Ein Draw-Template mit
`0x000F022F` steht als Literalpool in `0x001325A0..0x001325A8`; der es
schreibende Builder beginnt bei `0x001323FC` und wird im Boot **nie**
ausgeführt (`g3ds.py guest-watch --pc 0x1323FC`: 0 Treffer; kein statisches
`bl`/Zeiger auf die Adresse – Aufruf über ein Objekt/Vtable).

**Folge:** M3 ist GPU-seitig nicht erreichbar; das Spiel erzeugt noch keine
Zeichenbefehle. Die GPU liefert auch keinen Zustand, auf den die Listen
warten: Das Spiel liest keine GPU-Register (`ReadHWRegs` kommt nicht vor),
und MemoryFill/DisplayTransfer werden nur zurückgesetzt
(`0x40001C/0x40002C` Maske 0xFF, `0x400C18` Maske 0xFF00), nie mit echten
Daten ausgelöst. Offen ist damit die Objekt-/Szenenquelle (Asset-/Thread-
Strang), nicht der PICA-Parser.

**Nachtrag Ereignisprüfung (2026-11-24):** Ein 25-s- und ein 200-s-Lauf mit
`HLE_PICA_DIAG=1`, `HLE_KLOG=1` belegen, dass der Gast **nicht** auf GPU-
Ereignisse wartet. AcquireRight (`0x0016`) und
RegisterInterruptRelayQueue (Event 31) kommen je einmal; der GSP-Handler
(Thread 6, LR `0x00142620`) wird ~114x/s aus Event 31 geweckt und drainiert
die RelayQueue (PDC0/PDC1 je VBlank plus P3D der Listen). Die
FrameBufferInfo wird im VBlank übernommen (2522 `SetBufferSwap`-Latches in
25 s, Pufferwechsel `1F300000/1F000000` <-> `1F346500/1F038400`). Thread 0
läuft durchgehend im Software-Videodecoder `fn_0016E4A0` (~29 M Bloecke in
12 s), während die 14 Setup-Listen/Frame weiterlaufen. Die fehlenden Draws
sind also die noch laufende Video-/Szenenphase, kein verschluckter
Interrupt. Der Draw-Builder `0x001323FC` bleibt unbetreten.

**Dabei behoben:** `runtime/gpu/gpu.c` schrieb die TextureCopy-Felder nach
0x307/0x308/0x309; Azahar (`regs_external.h`, `DisplayTransferConfig`) legt
`texture_copy.size`/`input_size`/`output_size` nach 0x308/0x309/0x30A
(0x306 Trigger, 0x307 Pad). Die bisherige Belegung machte jede TextureCopy
zum No-op (size im Pad). Test: `tests/pica_selftest.c::test_gpu_mmio`
(Registerablage, 16-Byte-Zeilen mit Gap, PPF-Trigger).

## Draw-Gate: Renderziel-Registry bleibt leer (2026-11-24)

**Befund (belegt, kein Recompiler-Fehler):** Der Draw-Gate `0x0027B34C`
bricht ab, weil `[renderer+0xB4C] == 0` ist. Renderer ist das BSS-Objekt
`0x00408808`; der Flush `0x0013657C` uebernimmt dort `[ctx+0x24]`, mit
`ctx = [renderer+0xD6C] = renderer+0x214` (erster der beiden eingebetteten
Render-Kontexte `+0x214`/`+0x458`).

**Schreibpfade auf `ctx+0x24`:** Der Bind (`fn_0011CAC4`, Block `0x0011CB58`)
speichert das Ergebnis des Registry-Lookups
`fn_0027BC50(renderer+0xA0, key)` dorthin; die Unbind-Pfade
(`fn_0026A84C` -> `0x00274070`, `fn_0011C0C0` -> `0x0011C0F0`, `0x0012D9EC`,
`0x00134618`, `0x001BE694`) schreiben 0.

**Laufzeit-Belege (natuerlicher Boot, 600 Frames):**
* `ARM_MEMWATCH` auf `0x00408A40` (ctx0+0x24) und `0x00408C84`
  (ctx1+0x24): 328 bzw. 404 Schreibzugriffe, **alle Wert 0**.
* `[0x00409574] = 0x00408A1C` (ctx0 aktiv), `[0x00409354] = 0` (Gate).
* Registry `renderer+0xA0`: `[0x00408918]` (Array) = 0, `[0x00408920]`
  (Count u16) = 0; nach dem BSS-Nullen nur die leere Konstruktion.
* `ARM_WATCH=0x00134900` (Comparator des Lookups): 0 Treffer – bei Count 0
  kehrt `fn_0027BC50` ohne Vergleich zurueck.
* Der Lookup wird mit echten Target-Ids aufgerufen (CoSim-Dump am 64. Treffer:
  `key = 0x2D2F398D`), die Registry liefert dafuer trotzdem 0.

**Co-Simulation (`tools/cosim`):** `fn_0027BC50` laeuft mit dem Dumpzustand in
Unicorn identisch (Ausrichtung gefunden, keine Abweichung, Rueckkehr im
Count==0-Zweig). `fn_001ED65C` (setzt `[renderer+0xD6C] = renderer+0x214`)
laesst sich in Unicorn nicht abschliessen, weil der Folgepfad Speicher
ausserhalb der vier moeglichen Dump-Regionen liest (VRAM/TLS); das ist eine
Werkzeuggrenze, kein Recompiler-Beleg.

**Folge:** Der Bind scheitert an fehlender Eingabe, nicht an Semantik: die
GL-Objekt-Registry am Renderer ist im gesamten Boot leer. Sie wird von der
Szenen-/GL-Ressourcen-Initialisierung befuellt, die in der Intro-/Y2R-
Videophase (`docs/WORKAROUNDS.md` §6) nicht erreicht wird. Kein Workaround
eingebaut.

## Software-Rasterizer: Performance-Stand (2026-11-24)

Ziel: beide Bildschirme (400x240 oben, 320x240 unten) mit 60 fps schaffen,
also zusammen 172.800 Pixel je 16,6-ms-Frame.

**Benchmark:** `python tools/test_pica_c.py --bench` (baut
`tests/pica_selftest.c` und startet es mit `PICA_BENCH=1`). 2000 texturierte
Dreiecke (40x25 Quads) fuellen 400x240 genau einmal; ein Draw ueber 6000
Vertices, 5 Varianten: `tex` (RGBA8), `solid` (ohne Textur), `tex+light`
(Fragment-Lighting mit einer Lichtquelle), `etc1a4` (Texturformat 13) und
`tex+depth` (D16, LessThan, Depth-Write). Gemessen wird die Wanduhrzeit je
vollstaendiger PICA-Kommandoliste (2 Warmlauf-Frames, dann Minimum aus 8).
Ohne `--bench` ist die Testausgabe unveraendert.

**Vorher/Nachher** (gleiche Maschine; zeitweise parallele Host-Last, daher
die Spannweite):

| Variante | vorher (Mittel 5) | nachher (Mittel 5) | nachher (min 8) |
|---|---|---|---|
| tex (RGBA8) | 9,7 ms (103 fps) | 5,45 ms (183 fps) | 5,1 ms (195 fps) |
| solid | 9,5 ms (105 fps) | 4,55 ms (220 fps) | 4,4 ms (227 fps) |
| tex+light | 15,9 ms (63 fps) | 10,9 ms (92 fps) | 10,7 ms (94 fps) |
| tex+depth | 9,9 ms (101 fps) | 5,25 ms (191 fps) | 5,0 ms (199 fps) |
| etc1a4 | – | 5,82 ms ohne / 5,20 ms mit Cache | 5,3 ms (190 fps) |

Damit liegt der 2D-/UI-Pfad (Textur + TEV, kein Lighting) fuer **beide**
Bildschirme zusammen bei ca. 10,3 ms und schafft 60 fps. Der voll beleuchtete
3D-Pfad braucht fuer einen Screen 10,7 ms; zwei solcher Screens wuerden das
Budget reissen. Naechster Hebel ist `p_compute_fragments` (Lichtschleife je
Pixel), danach das Per-Pixel-Herausziehen der TEV-Konfiguration.

**Was geaendert wurde** (`runtime/gpu/gpu.c`, alles ohne Semantikaenderung –
alle PICA-Tests bleiben bit-identisch):

1. **Kantenfunktionen inkrementell** (`p_process_tri`): `w0..w2` werden je
   Zeile einmal exakt berechnet und je 16er-Pixelschritt um
   `-16*(y2-y1)` fortgeschrieben. Ganzzahlig exakt, also identisch zur
   Neuberechnung (Azahar rechnet zwar neu, das Ergebnis ist dasselbe).
2. **Bounding-Box/Scissor** bleibt wie in Azahar, aber Framebuffer-Groesse,
   Scissor-Modus und Kanten-Bias werden einmal je Dreieck statt je Pixel aus
   den Registern gelesen.
3. **Frueher Depth-Abbruch**: Tiefe haengt nur von den Baryzentren ab und
   wird deshalb vor Textur/TEV berechnet. Ist der Depth-Test aktiv und
   Stencil aus, wird rein lesend verglichen (`p_depth_prepass_ok`) und bei
   Fehlschlag der Pixel verworfen. Alpha-Test-, Fog- und Stencil-Reihenfolge
   bleiben unveraendert (Stencil schreibt bei Fehlschlag und nutzt weiter den
   regulaeren Pfad).
4. **Ungenutzte Arbeit uebersprungen**: Quaternion/View werden nur bei
   aktivem Lighting interpoliert, UV nur fuer aktive Textur-Einheiten (oder
   wenn die prozedurale Textur sie als Quelle waehlt), `tc0_w` nur fuer die
   Texturtypen 1..4, deaktivierte Einheiten werden nicht gesampelt.
5. **TEV-Durchreichstufen**: Eine Stufe mit `Replace(Previous)`, ohne
   Modifier, Skalierung 1x und ohne Combiner-Buffer-Schreibzugriff ist
   wirkungslos und wird uebersprungen (Stufe 0 ausgenommen, dort ersetzt die
   Hardware Previous durch Quelle 3). Das trifft die 5 Folgestufen der
   ueblichen `emit_tev0`-Konfiguration und viele Spiel-Listen.
6. **Farbziel-Fastpath**: LogicOp Copy ohne Blending und mit voller
   Kanalmaske schreibt das TEV-Fragment direkt, ohne das Ziel zu lesen.
7. **Textur-Kachel-Cache** (`p_texcache_*`): 8x8-Kacheln werden einmal als
   RGBA8 dekodiert (64 Texel) und nur fuer ETC1/ETC1A4 benutzt, weil dort die
   Dekodierung teurer ist als der Lookup. Gueltigkeit: beim Kachelwechsel
   `memcmp` gegen eine Kopie der Quellkachel; je Draw wird die Kurzpruefung
   zurueckgesetzt. Damit erkennt der Cache jede Speicheraenderung (Upload,
   DisplayTransfer, CPU-Schreibzugriff) ohne Hash-Kollisionsrisiko. Grosse
   Texturen (> 4 MiB Cache) und Sonderfaelle (Cube-Face-Adressen, Breite/
   Hoehe nicht durch 8 teilbar) fallen auf die direkte Dekodierung zurueck.
   Test: `tests/pica_selftest.c::test_texcache_etc1` (zwei Draws, dazwischen
   wird der ETC1-Block im Gastspielspeicher geaendert; Erwartung (255,8,8) ->
   (8,8,8) mit unveraendertem Alpha 0x77).

**Offen:** Kachel-Parallelisierung mit Threads (deterministisch nur mit
Kachel-Bins und fester Band-Reihenfolge; lohnt erst, wenn der
Lighting-Hotspot beseitigt ist), Mipmaps, sowie eine TEV-/Texturzustands-
Struktur je Draw statt Registerlesen je Pixel.

## Threads und Ton (2026-11-25)

* Einziger Gast-Thread auf dem SysCore (processor_id 1): Prioritaet 33,
  laut Verhalten der Sound-Thread (wartet auf den DSP-Pipe-Interrupt und
  fuellt die Stream-Puffer nach). Haelt der Software-Rasterizer die
  Gast-Sperre, verhungert er -> exakte Null-Luecken 35..140 ms in der
  Titelmusik (`HLE_AUDIO_WAV`). Behoben durch die Sperr-Abgabe waehrend
  GPU-Arbeit (`gx_run_inline` in `runtime/kernel/hle.c`).
* Audiopuffer liegen im Linear-Heap (FCRAM phys 0x20000000+x = virtuell
  0x14000000+x).
* **Musikaussetzer behoben (2026-11-25 nachmittags):** Ursache waren
  gebuendelt zugestellte DSP-Pipe-Interrupts (der DSP-Thread stellte nur per
  TryEnter zu; bei belegter Gast-Sperre kamen ~4 Frames als ein Interrupt,
  15..23 ms spaet, `HLE_WSTAT`). Seit der blockierenden Zustellung je Frame:
  Luecken 0/0/1 statt 10/8/12 je ~40 s Titelmusik (A/B je 3 Laeufe).
* Musik-Stream: je Kanal ein Ring aus 5 ADPCM-Puffern a 8 KB (14336 Samples,
  0,438 s) an festen Adressen um 0x2031xxxx; ein Umlauf dauert 2,19 s. Die
  verbleibenden Null-Luecken der Titelmusik (master 70b9f7a: 6..13 Luecken je
  ~40 s, 20..110 ms) kommen genau in diesem Takt -> das Nachfuellen kommt
  zu spaet, nicht der DSP-HLE (Filmton ist sample-genau, DSP gegen Azahar
  abgeglichen). Messung: `HLE_AUDIO_WAV` + Lueckensuche; Streuung zwischen
  Laeufen gross, daher immer >= 3 Laeufe vergleichen.
* Thread 14 (Prio 46) entpackt (Bitbaum-Schleife 0x270D20..0x270D84) und
  macht am Titel ~45 % aller Gast-Bloecke aus; Kandidat fuer den Stream-
  Nachschub.
* Sampling-Profil am Titel: ~95 % der Thread-Zeit in Wartefunktionen,
  Gastcode kaum sichtbar, Raster-Worker ~77 % untaetig -> Bildrate und
  Nachschub sind durch die kooperative Gast-Sperre begrenzt, nicht durch
  Rechenleistung. Erfolglos getestet (je A/B, schlechter als master):
  Sleep(0) statt Sleep(1) beim Wiedereintritt, Sperr-Uebergabe per Zaehler,
  Abgabe in hle_pump nur bei bereitem hoeher-prioren Thread, 16x groesseres
  hle_pump-Intervall.
* A/B-Messungen am 2026-11-25 nachmittags (HW-Renderer, Gast-Frames bei
  Host-Frame 1200, je 3 Laeufe, master ~790): SysCore-Thread ohne Sperre +
  CAS-Monitor ~705 (kein Gewinn), asynchroner GX-Worker ~684, praeziser
  SleepThread 0 (Boot-Haenger) bzw. 303. Sichtbare fps: SW 10, HW 20 (Spiel
  an VBlanks gekoppelt). SleepThread-Nutzer (60 s): tid 0 1702x 1 ms
  (lr 0x10208C), tid 8 4708x 1 ms, tid 9 8813x 1 ms, tid 10-12 je ~3000x 7 ms.
  Entwurf fuer den naechsten Schritt: docs/IDEAS.md "Scheduler nach
  Azahar-Vorbild".
* Staffelstab-Scheduler + asynchroner GX-Worker (Branch `claude/scheduler`,
  2026-11-25 abends, A/B gegen master je 3 Laeufe HW, `--shot-every 100`):
  Titel ab Host-Frame 2700 statt 3200-3300, Gast-Frames am Titel 108-112
  statt 100-101 je 300 Host-Frames, gast@3900 1903-1918 statt 1878/1902
  (zwei master-Laeufe blieben am Titel stehen: 1636 bzw. Bildrate 10),
  Musikluecken 0/0/0 statt 1/0/4. **Aber gast@1200 nur 623-637 statt
  ~795:** master zeigt in Frame 700-1050 schwarze, billige Ladeframes mit
  60 fps, der Stab-Port laedt schneller (Thread 14, Prio 46, laeuft vor dem
  Hauptthread) und steckt dann schon in der teuren Intro-Szene (~30 fps).
  Gast-Frames bei festem Host-Frame messen also auch die Ladephase mit;
  Zeit bis zum Titel und Gast-fps am Titel sind die saubereren Groessen.
  SW-Renderer (je 1 Lauf): Titel 3500 statt 3400, Gast-fps am Titel gleich
  (50/300), gast@1200 460 statt 797, gast@3900 1086 statt 1520.
  Ohne GX-Worker (nur Stab) HW: Titel ebenfalls 2700, gast@3900 ~1780.
  `HLE_YSTAT` am Titel (HW): Render-Thread 6 (Prio 26) ~640 ms/s in
  GPU-Arbeit, Hauptthread ~920 ms/s im Arbiter, Leerlauf ~85 %, ~4000
  Thread-Wechsel/s -> Engpass ist die GPU-Emulation, nicht der Scheduler.
* DSP-Frame beim Stabhalter (2026-11-25 nachts, gegen master d5de998, HW,
  `HLE_LOG=1 HLE_AUDIO_WAV`, `--shot-every 100`): Der Takt-Thread meldet
  nur "Frame faellig", der Stabhalter fuehrt ihn zwischen Gast-Bloecken aus
  (Haenger 2: Status nie mehr halb aus Frame N, halb aus N+1). Stillstand bis
  Frame 4000: neu 0/8 (4 einzeln, 2x2 parallel), master 2/8. Echtzeit
  WAV/Laufzeit 0,94 (die ersten ~4 s ist der DSP aus) mit 1 Unterlauf, master
  0,64-0,84 mit 112-333 Unterlaeufen. Musikluecken 0 (master 0-3). Titel ab
  2800 statt 3300-3400; Gast-Frames am Titel 107-114 statt 100 je 300
  Host-Frames; gast@1200 ~610 statt ~870, gast@3900 ~1785 (parallel ~1700)
  statt ~2000 (master zeigt laenger billige Lade-/Logoframes, siehe oben).
  Kopplung an den Frame-Counter: in 13 677 Frames warteten nur 7 auf die
  Spielantwort, 1 lief nach einer Periode ohne Antwort; ohne Kopplung
  ebenfalls 0/8 Stillstand bei gleicher Echtzeit -> bleibt als Sicherung, weil
  beide Kerne einen Stab teilen (ein hoeher priorisierter Thread koennte den
  Sound-Thread zwischen zwei Frames verdraengen). SW (je 2 Laeufe, 7000
  Frames): Titel 3600/3700 statt 5000, Echtzeit 0,99-1,00 statt 0,43-0,57,
  gast@3900 ~965 statt ~1415 (master noch in Ladephase), ein master-Lauf
  blieb stehen. Neues Spiel bis zur Treppenszene (Frame 6300) in beiden.

## Neues Spiel (M11, 2026-11-25)

* Titel -> "New Game" per Touch (unterer Bildschirm, ca. 160,118) ->
  Namenseingabe (Bildschirmtastatur, "OK!" bei ca. 160,225) -> erste
  Spielszene (Hangar, Luke und Emmy auf der Treppe, Untertitel). Bewaehrte
  Folge: `--press touch@3600:20:160:118,touch@4500:12:55:111,touch@4560:12:170:135,touch@4620:12:112:135,touch@4800:15:160:225`
  (Host-Frames, --renderer hw).
* Mit vorhandenem Spielstand zeigt das Titelmenue drei Eintraege: New Game
  (160,64), Continue (160,118), Bonuses; (160,118) waere dann Continue.
  `tools/scene.py erste-szene` faehrt die Folge in Gast-Frames ab
  (New Game g1800, Tastatur ab ~g2000, Name "abc", "OK!" g2400); der Prolog
  laeuft ohne Eingabe bis zum Titelbild von Raetsel 001 (~g5500).
* Raetsel 001 "Airship's Destination": 4x4-Raster (S C C F / C F C C /
  C C C C / C F C C, S = Luftschiff, F = Tankstelle, 4 Tankeinheiten);
  einzige Route: runter bis unten, (3,1), (2,1), (2,2), (1,2), (1,1),
  (0,1)..(0,3), runter bis (3,3), Ziel (3,2) "Froenborg". Beim ersten Mal
  verschluckt ein Tutorial-Hinweis den ersten Tipp. Danach Erklaerung,
  Prologende, Mysteries-Bildschirm ("OK!"), dann erstes Speicherangebot
  (Speicherfrage, OK! bei 100,147 -> Slot-Auswahl).
* Gast-Zaehler auf Standbildern: zeigt das Spiel ein unveraendertes Bild
  (z. B. Raetsel-Titel "001", wartet auf Beruehrung), veroeffentlicht es kaum
  neue FrameBufferInfos - der Zaehler steigt dann nur ~1 je 20 Host-Frames.
  Eingaben dort mit kleinem Gast-Abstand planen.
* Nach "OK!" hing das Spiel frueher: der Formatierer (Thumb, 0x10024E
  `blx r2`) ruft einen Lese-Callback 0x100999, dessen Adresse in 0x1009A2 per
  `ldr r1,[pc,#0x14]` + `add r1, pc` gebildet wird; der Scanner kannte das
  Muster nicht -> Callback nie dekodiert -> Aufruf im No-op -> Endlosschleife.
* Offen: sporadischer Haenger bei 0x14F5CC (Stream-Pufferliste mit
  Selbstverweis), siehe Untersuchung Haenger 2.
* Stillstand in der ersten Inworld-Szene (2026-11-26, Nutzerlauf, Gast-
  Zaehler steht, kein Gast-Block mehr; letzter Block 0x134AE8 = Abschluss-
  Callback eines endenden Threads, Hauptthread in svcArbitrateAddress
  Signal): Thread-Ids wurden als (n + 1) & 15 vergeben. Das Spiel erzeugt bis
  zur ersten Szene 16 Threads (HLE_THR_LOG), der 16. (Prio 46) bekam Id 0 wie
  der Hauptthread; spaetere teilen sich Ids mit lebenden Threads. Beim
  Thread-Ende trug thread_signal_exit alle Warteeintraege und Kernel-Mutexe
  der Id aus -> ein lebender Waiter gleicher Id stand ohne eigenen Eintrag
  da, galt fuer den Scheduler als "immer bereit", fand sein Objekt nicht
  signalisiert und waehlte sich als bester Thread endlos selbst (kein
  Gastcode, Hauptthread verhungert). Fix: eindeutige Ids (ks_thread_id, wie
  Azahars next_thread_id), hs_wait traegt sich neu ein, falls der Eintrag
  nicht mehr ihm gehoert, Waechter unter HLE_STALLDUMP.

## Bildrate 3D-Dialog Froenborg (HW-Renderer, 2026-11-26)

* Vorher: jeder Draw mit Fragment-Lighting fiel auf den Software-Rasterizer
  zurueck (Render-Thread 92 % aktiv, p_shade_rows 44 %), 18-19 Gast-Frames
  je 300 Host-Frames, 19 sichtbare Bildwechsel (Aufnahme alle 2 Frames).
* Lighting im Pixelshader allein brachte nichts (17-18): gpu.c reicht jedes
  Dreieck einzeln weiter, D3D wartete beim Rueckschreiben ~2 s je 5 s auf
  ~45 000 Einzel-Draws/s. Die Figuren blenden mit RGB Add SrcA/1-SrcA und
  Alpha **Max** SrcA/DstA (Shader-Blending mit Zielkopie je Draw).
* Nachher (Batching + Ueberlappungspruefung, Zustand nur nach
  Registeraenderung, schnellerer Texturhash): 50-53 Gast-Frames je 300,
  49 sichtbare Wechsel; Render-Thread p_shader_run (Vertex-Shader auf der
  CPU) 43 %, `[hwtime]`: ~4 500 Batches/s fuer ~130 000 Dreiecke/s.
* Vertex-Shading je Draw (2026-11-26, `p_vs_shade_draw`): jeder Index nur
  einmal gerechnet (`[vshade]`: ~34 % der Draw-Positionen sind eindeutig),
  eindeutige Vertices auf den Raster-Pool verteilt. A/B je 3 Laeufe,
  Gast-Frames 5700-8400: vorher 467/471/469 (50 je 300), nachher
  944/970/969 (100 je 300); sichtbare Wechsel 6600-6900: 50/50/49 ->
  98/100/100, also 10 -> 20 Gast-fps (6 -> 3 VBlanks je Gast-Frame; die
  Rate rastet auf 50/75/100 je 300 ein, ein 512er-Cache allein gab 75).
  Danach Render-Thread 62 % aktiv; p_shader_run 11 %, cov_mark 8 %, texslot_upload 8 %,
  hw_flush_to_guest 6 %, p_clip_edge 6 %, hw_begin_draw 5 % der Samples.
* Render-Thread-Kosten (2026-11-26, `HLE_GTIME`, Werte je 5 s in der Szene):
  `hw_flush_to_guest` wartete ~0,9-1,2 s auf `Map`, weil der Treiber alle
  Draws einer Liste sammelte und die GPU erst beim Rueckschreiben begann
  (~100 Rueckschreibungen/s). Die Textur 0x1F112280 (512x1024 RGBA8, 2 MiB,
  enthaelt das 240x400-Ziel) wurde je Gast-Frame voll neu dekodiert
  (30 Uploads/s zu ~3 ms). Massnahmen: Flush alle 32 D3D-Draws,
  Teil-Upload nur geaenderter Kachelzeilen + RGBA8-Direktdekoder,
  Zeilenspannen in `cov_mark`, RGBA8-Rueckschreiben ohne Pruefung je Pixel.
  A/B im Wechsel, Gast-Frames 5700-8400 / sichtbare Wechsel oben 6600-6900:

  | Variante | Lauf 1 | Lauf 2 | Lauf 3 |
  |---|---|---|---|
  | vorher (f8d4367) | 939 / 100 | 921 / 100 | 933 / 99 |
  | nur CPU-Posten (ohne Flush) | 973 / 100 | 974 / 100 | 972 / 100 |
  | dito, Vergleichslauf | 974 / 100 | 973 / 100 | 973 / 100 |
  | mit Flush alle 32 Draws | 1327 / 149 | 1344 / 150 | 1346 / 150 |
  | Endstand (Commit) | 1345 / 150 | 1348 / 150 | 1347 / 150 |

  Also 20 -> 30 Gast-fps (3 -> 2 VBlanks je Gast-Frame). `[hwtime]` je 5 s:
  vorher begin 927 ms, tri 514 ms, flush 1222 ms (davon warten 867);
  nachher bei 1,5-facher Arbeit begin 888, tri 574, flush 583 (warten 279).
  Die CPU-Posten allein senkten die Rechenzeit (begin+tri+flush ohne
  Warten 1,8 s -> 1,15 s), verschoben sie aber nur ins Warten; erst die
  fruehe Uebergabe macht daraus Bildrate. Profil danach (Render-Thread
  73 % aktiv): p_shader_run 17 %, p_clip_edge 8 %, hw_begin_draw 7 %,
  hw_flush_to_guest 5 %, p_emit_tri 5 %, p_ext_transfer 3 %,
  depth_from_guest 3 %, cov_row_span+cov_mark 6 %; texslot_upload nicht mehr
  sichtbar. Verworfen: Schichten statt Batch-Wechsel bei Ueberlappung
  (45 600 -> 16 400 D3D-Draws je 5 s, aber nicht schneller).

## Kosten Shader-Blending im 3D-Dialog (M17, 2026-11-26)

Echtzeit, `--renderer hw`, Froenborg-Dialog g4400..5600 (Gast-fps je 300
Host-Frames, Obergrenze 30), `HLE_HW_STATE=1` je 5 s:

| Variante | Gast-fps | Segmente | tri_ms | warten |
|---|---|---|---|---|
| master (Shader-Blending ausser Zero/One) | 28,4-29,1 | 72 000 | 790 | 365 |
| Blending wie vor M9 (nur Mischfaelle im Shader) | 29,8 | 66 400 | 585 | 310 |
| Experiment: ohne Momentaufnahme (falsches Bild) | 29,4 | 73 700 | 790 | 131 |
| Experiment: ohne Ueberschneidungspruefung (falsches Bild) | ~29,6 | 8 300 | 95 | 370 |
| Abdeckung je 8x8-Kachel (Bitmaske) statt je Pixel | 28,7 | 71 800 | 760 | 370 |
| Segmente mit einem Map je Batch | 19,9 | 50 000 | 415 | 435 |
| dito, spaetestens alle 32 Segmente zeichnen | 24,1 | 55 500 | 570 | 335 |
| Uebergabe alle 8 statt 32 Draws | 24,7 | 63 000 | 865 | 145 |
| Uebergabe alle 256 Draws | 19,9 | 50 000 | 480 | 830 |
| Software-Renderer (Vergleich) | 4,3 | - | - | - |

* Der Aufpreis (~1 Gast-fps, Gast steht sonst an der 30er-Grenze) kommt
  von ~720 000 zusaetzlich geprueften Dreiecken je 5 s und ~6 000
  zusaetzlichen Segmenten. Je Segment kostet `pend_flush` ~10 us
  CPU (Map, Kopie, Draw), auf der GPU serialisiert jede Momentaufnahme
  (Kopie liest, was der vorige Draw schreibt): ohne Kopien sinkt das
  Warten am Listenende von 365 auf 131 ms je 5 s.
* Die Pixelmarkierung selbst ist billig (Kachel-Bitmasken: kein Gewinn).
  Alles, was die Uebergabe an die GPU buendelt oder verzoegert, kostet
  deutlich mehr Bildrate, als es CPU spart (GPU beginnt spaeter, Warten
  am Listenende waechst).
* Ein beweisbar gleicher billigerer Weg fehlt: D3D-Festfunktions-Blending
  rundet, die PICA schneidet ab; Rasterizer-Ordered-Views scheitern am
  Tiefenwert aus dem Shader (SV_Depth) vor dem Tiefentest. Stand bleibt
  daher master; Titel/Menue unberuehrt (60 Gast-fps).

## Darstellungsfehler 3D-Figuren (Nutzerbeobachtung 2026-11-25, behoben 2026-11-26)

* Ursache: D16-Tiefenpuffer, nur das Low-Byte wurde geschrieben (p_depth_set);
  Haar-/Hutnetze hinter den Koepfen bestanden den Tiefentest und lagen ueber den
  Gesichtern. Nebenbei quat/view/tc0_w perspektivkorrekt (Lighting).

* 3D-Modell von Layton (Dialog-/Inworld-Szene, --renderer hw, Host-Frame
  ~43440) wirkt grob: kantig, sehr dunkle/flache Schattierung, keine
  Umrisslinie/Cel-Schattierung. Bild: scratch/befunde/layton_modell_hw.png.
  Zu pruefen: Texturfilter/Mip-Stufen, Umriss-Pass (Stencil/Depth/Polygon-Offset), und
  ob der Software-Renderer dasselbe Bild liefert.
* 3D-Figuren im Dialog (Froenborg, Host-Frame ~23040, Bild
  scratch/befunde/figuren_dialog_hw.png): Gesichter/Haare von Layton, Emmy
  und Luke sind einfarbige Flaechen (orange/braun) ohne Augen-/Haardetails;
  2D-Hintergrund, Dialogbox und Schrift sind korrekt. Verdacht:
  Texturkoordinaten bzw. Texturzuordnung der 3D-Modelle (es wird praktisch
  ein Texel gesampelt) - Vertex-Shader-Ausgabe (texcoord-Zuordnung,
  0x50-0x56), Textur-Einheit/-Adresse, Mipmaps.
* Bildrate in 3D-Szenen und Raetseln ~3 fps (Nutzer).
* Speichern funktioniert seit den cecd:u-Antworten (Stop, GetCecdState,
  Event-Handles); vorher hing das Spiel nach der Speicherfrage.
* Laden ("Continue" im Titel) vom Nutzer bestaetigt (2026-11-26): Spiel
  setzt in Froenborg fort. Spielstand liegt unter
  out/savedata/savedata/0000000000000000/data/00000001/ (game0.lt6, head.lt6,
  verschluesselt/komprimiert). Offen: Pfad nutzt Programm-ID 0 statt der
  echten Titel-ID (nur fuer Austausch mit Konsole/Azahar relevant).

## SW/HW-Bildvergleich (M9, 2026-11-26)

`tools/scene.py froenborg` (g50..g4450) und `fixture-raetsel1 --target 7500`
(Titel, Namenseingabe, erste Szene, Raetsel-Titelkarte, Raetsel 001), je
`--every 50` mit `--renderer soft` und `hw`, `--deterministic`;
`tools/rendercmp.py`. Werte: oben/unten, Maximum ueber alle Bilder.

| Szene | Stand | MAD (Mittel) | max %>8 | max %>32 | Bilder mit Cluster |
|---|---|---|---|---|---|
| froenborg (89) | vorher | 0,94 / 0,013 | 7,2 / 0 | 3,4 / 0 | 5 / 0 |
| froenborg (89) | nachher | 0,60 / 0,002 | 0,03 / 0 | 0,016 / 0 | 0 / 0 |
| raetsel (150) | vorher | 0,98 / 0,056 | 28,1 / 0,47 | 6,4 / 0,46 | 13 / 4 |
| raetsel (150) | nachher | 0,48 / 0,021 | 3,0 / 0,47 | 0,87 / 0,46 | 12 / 4 |

Behobene Ursachen (HW-Pfad, runtime/gpu, Tests X0..X2 in hw_selftest.c):
* D3D rastet Ecken auf 1/256 Pixel ein, die PICA auf 1/16: Sprite-Kanten
  auf halben Pixeln sprangen um ein Pixel (Titelkarte "001", Ziffern).
* Festfunktions-Blending rundet, die PICA schneidet ab: je Alpha-Ebene
  +1 LSB, gestapelte Nebel-Ebenen am Titel bis +5.
* Nearest-Texelwahl bei Pixelmitte exakt auf Texelgrenze (2:1-Composite der
  3D-Figuren 512x1024 -> 240x400): die GPU lag knapp unter k, ganze
  Figurenebene um einen Texel versetzt (Mund-/Augenlinien fehlten).
  Texelwahl jetzt auf 1/4096 Texel gerundet (1/256: Titel-Ebenen kippen,
  1/16384: zu fein, Figuren wieder versetzt).
* Kosten Shader-Blending fuer alle Faktoren ausser Zero/One: Echtzeit
  froenborg g0..4450 gleiche Gast-fps (59,8 Host-fps, gast 4356 statt 4373
  am Ende im 3D-Dialog), [hwtime] tri_ms 9 -> 363 je 5 s am Titel.

Rest (kein HW-Fehler): Pixelmitten genau auf Texelgrenzen entscheidet der
SW-Pfad mit float32-Baryzentren dreiecksabhaengig (Selbsttest X2: 4826 von
96000 Pixeln auf dem Nachbartexel, je Dreieck eine Haelfte; sichtbar als
dreieckige 1-LSB-Flaechen im Intro und der Namenseingabe). Daher bleiben:
Raetsel-Titelkarte (Schrift "Airship's Destination" und Vorhang, 286 px > 32),
Luftschiff in Raetsel 001 nur in geraden Gast-Frames (halbe Pixelposition,
285-353 px > 32), oben ein symmetrisches +-1..4-Rauschen auf ~50 % der
Pixel (MAD 0,6-0,85). Die SW-Rechnung haengt zudem an FMA-Kontraktion des
Compilers (zig cc nativ: 147 vfmadd in gpu.c).

## Texturfilter der internen Aufloesung (2026-11-27, Branch texture-filter, in master 2c025fc)

* **Textbox ohne Zwischenziel:** Diagnosezaehlung im 3D-Dialog Froenborg
  (Skala 3, je Draw Ziel + gebundene Texturen, Textur == Farbziel einer
  Oberflaeche?): einziges Render-to-Texture-Zwischenziel ist das
  512x800-Ziel der 3D-Figuren (ETC1-Texturen), gesampelt als
  512x1024-RGBA8-Textur. Alle uebrigen Draws auf dem Bildschirmziel
  (Textbox, Schrift, 2D-Grafik, unterer Screen) sampeln direkt
  Gast-Texturen (RGBA8/RGB8/ETC1/ETC1A4), keine davon ist ein Renderziel.
  Die Schrift wird also direkt aus der Glyphen-Textur gezeichnet, der
  Texturfilter greift dort.
* Viele dieser 2D-Texturen setzen Vergroesserung "linear" (0x83 Bit 1),
  erscheinen nativ aber 1:1; deshalb gilt der Spiel-Linearfilter im
  Texturfilter nur fuer nativ vergroesserte Texturen.
* **Kosten** (RTX 5070 Ti, Skala 3). Echtzeit-Gast-fps
  (`[port] gast=` je 300 Host-Frames, Wandzeit aus der Host-Rate):

  | Szene | none | linear | xbrz |
  |---|---|---|---|
  | Titel g2100-2700 | 59,3 | 59,9 | 59,5 |
  | Slot-Menue | 29,9 | 29,9 | 29,9 |
  | 3D-Dialog g4400-5600 | 20,3 | 19,9 | 19,9-20,0 |

  Deterministisch (GPU-gebunden) wartet `hw_flush_to_guest` am Titel
  0,55 ms je Rueckschreiben ohne Filter, 0,65 ms mit linear/xbrz
  ([hwtime] `warten`, je 5 s). Davon kommt praktisch alles von der
  groesseren Pixelshader-Variante (Register), nicht vom Filter selbst
  und nicht vom Geometry-Shader (Experiment: GS mit nativem PS 0,47 ms).
  Raetsel 001 (deterministisch, letztes 5-s-Fenster bis g7400, viel 2D):
  1,31 / 1,75 / 2,41 ms je Rueckschreiben (none/linear/xbrz); 3D-Dialog
  0,75 / 0,94 / 1,25. Raetsel 001 in Echtzeit nicht gemessen: die
  `fixture-raetsel1`-Eingaben mit Host-Versatz (`g...+h`) treffen in
  Echtzeit nicht, der Lauf blieb vor dem Raetsel stehen (g6857).
  Startverzoegerung: Uebersetzen der Filter-Variante ~13 s; der erste
  Entwurf wartete darauf (Echtzeit: 12,6 s Standbild beim Start), jetzt
  ungefiltert bis fertig (ausser `--deterministic`).
  Verworfen: `?:` zur Filterwahl (HLSL wertet beide Seiten aus, linear so
  teuer wie xbrz), xBRZ-Kern als float4-Array (100 Register; Array als
  Funktionsparameter kopiert: Titel 75 -> 27 Host-fps deterministisch),
  ungefiltertes Sampling vorab mit konstanten Einheiten (kein Gewinn,
  Uebersetzen 14 s).

## Performance 3D-Dialog (Arbeitspaket 8, 2026-11-30, Branch perf, in master 485295d)

**Befund: die serielle GX-Arbeit je Gast-Frame entscheidet, nicht die GPU.**

* Zeitleiste (`HLE_FTRACE`, Echtzeit, Dialog Froenborg): Der Render-Thread
  (Scheduler-Index 6) reicht je Gast-Frame ~8 Kommandolisten einzeln ein
  und wartet jeweils auf P3D; der GX-Worker arbeitet sie ohne Luecke ab.
  Je Gast-Frame zwei Durchgaenge aus [Figuren-Zwischenziel ~10 ms,
  Bildschirm ~5-7 ms, DisplayTransfer 0,5 ms]. master Skala 1: Ende nach
  ~34-36 ms, Skala 3: ~37,6 ms - also knapp nach dem zweiten VBlank
  (33,3 ms), das Bild kommt erst am dritten: 20 statt 30 Gast-fps. Die
  Rate springt deshalb zwischen 20 und 30 (Skala 1 schwankte zwischen
  21 und 26 Gast-fps je Lauf). Diese Trace-Laeufe hatten zeitweise
  Fremdlast (zweiter port.exe); ohne sie liegt master knapp unter der
  Schwelle (Echtzeit-Tabelle unten) - der Einbruch haengt also am
  fehlenden Abstand.
* GPU-Auslastung im Dialog (nvidia-smi) nur 36-42 % (Skala 3). Gast-CPU
  kaum beteiligt (Hauptthread 89 % im Arbiter, Render-Thread wartet).
* Profil GX-Worker (Sampler mit Modulzuordnung, Skala 3, master): aktiv
  54 %, davon `p_shader_run` 7 %, `p_clip_edge` 6 %, `hw_begin_draw` 5 %,
  `p_emit_tri`/`p_raster_tri` 5 %, `cov_mark`+`cov_row_span` 8 %,
  `hw_flush_to_guest` 4 %, `depth_from_guest` 3 %, CPU-DisplayTransfer 2 %,
  Treiber 2-3 %; der Rest wartet (Rueckschreiben, Raster-Pool, Leerlauf).
* `HLE_GTIME` misst je Draw/Dreieck mit QPC und kostet dabei selbst bis
  zu ~20 % (Skala 1: 21 statt 26 Gast-fps) - fps nie mit `HLE_GTIME`
  vergleichen. Fuer A/B: `HLE_GXSTAT` (CPU-Zyklen des GX-Workers je
  Gast-Frame, unempfindlich gegen fremde Last) und deterministische Laeufe
  (Gast wartet jeden GX-Befehl ab, Rate ohne VBlank-Raster). Waehrend der
  Messungen lief zeitweise ein zweiter port.exe (anderer Worktree):
  Wandzeit-Raten schwankten bis 30 %, daher je Variante mehrere Laeufe.

Experimente (deterministisch, froenborg bis g5400, Dialog ab g4500; GX =
Befehlszeit bzw. Worker-Zyklen je Gast-Frame, `HLE_GXSTAT`):

| Hypothese / Variante | Ergebnis | Entscheidung |
|---|---|---|
| Map beim Rueckschreiben wartet auf den internen Durchgang: diesen in einen Deferred Context, Ausfuehrung erst hinter der Rueckschreibkopie | 22,3 statt 25,3 Gast-fps (je 3 Laeufe), `warten` stieg | verworfen (die GPU arbeitet die Kette trotzdem seriell ab; ExecuteCommandList + Zustand kosten) |
| Interne Momentaufnahmen serialisieren die GPU (Experiment ohne, falsches Bild) | Echtzeit unveraendert 20 Gast-fps; GX -0,3 ms/Frame | nicht die Ursache |
| Interner Durchgang ganz ohne Draws/Kopien (Experiment) | GX 28,2 -> 26,8 ms/Frame (Skala 3 nach den Fixes) | Restkosten der internen Aufloesung ~1,4 ms/Frame |
| Clipping jedes Dreiecks gegen 7 Ebenen: Schnellweg fuer klar innen liegende Dreiecke | 116,9 -> 102,5 MZyklen/Frame | uebernommen (bitgleich) |
| Zielwechsel legt alle D3D-Ziele neu an: Zielcache | 102,5 -> 101,9 MZyklen; `behalten=0` (MemoryFill loescht die Ziele je Halbbild) | uebernommen (spart Anlegen) |
| Laden/Rueckschreiben pixelweise: Kachel-Schnellweg RGBA8/D16/D24S8; Oberflaechen-Pflege nur fuer Bildschirmziele (bisher bei Skala 3 je Laden des Figurenziels Farb-, Tiefen- und 8 Stencil-Durchgaenge in 1536x2400 plus Hashes) | GX 30,4 -> 28,2 ms/Frame (Skala 3) | uebernommen (bitgleich, hd-Bilder auch) |
| Raster-Pool-Uebergabe mit aktivem Warten statt Ereignis (Weckzeit) | GX 28,1 -> 28,0 ms/Frame, mehr CPU | verworfen |
| MemoryFill (je Halbbild mehrere MB) Element fuer Element: Muster einmal schreiben, verdoppelnd kopieren | 97,1 -> 93,0 MZyklen/Frame, GX 28,3 -> 27,2 ms/Frame | uebernommen (gleiche Bytes) |

Ergebnis deterministisch (Dialog, GX-Befehlszeit je Gast-Frame): Skala 1
27,2 ms, Skala 3 28,1 ms vor bzw. 27,2 ms nach dem MemoryFill-Schnellweg
(master Skala 3: 34-39 ms). Die interne
Aufloesung kostet damit noch ~1 ms je Gast-Frame; die Grundlast (~27 ms
Vertex-Shading, Clipping, Ueberlappungspruefung, D3D-Aufrufe, Laden und
Rueckschreiben der Ziele) liegt knapp unter der 33-ms-Schwelle.

Echtzeit (Stand a4c6594 gegen master e0d2bc6, `--realtime`, Gast-fps aus den
`[port]`-Zeilen je 300 Host-Frames, Fenster Standardgroesse, kein zweiter
port.exe; je 1-2 Laeufe, Spiel begrenzt den Dialog auf 30, Titel/Menue auf
60; "Story" = Rueckblick-Bildschirme g3100-4300, wechselt zwischen 60 und 30):

| Szene | Skala | master | perf |
|---|---|---|---|
| Titel g1800-2450 | 1 / 2 / 3 | 59,8 / 59,7 / 59,8 | 59,8 / 59,8 / 59,8 |
| Slot-Menue g2400-2760 | 1 / 2 / 3 | 59,6-59,8 / 59,7 / 59,8 | 59,8-59,9 / 59,8 / 59,8 |
| Story g3100-4300 | 1 / 2 / 3 | 42,5-42,6 / 42,4 / 42,4-42,5 | 42,5-42,6 / 42,6 / 42,6 |
| 3D-Dialog g4500-5600 | 1 | 29,9 / 29,9 | 29,9 / 29,9 |
| 3D-Dialog | 2 | 29,2 | 29,9 |
| 3D-Dialog | 3 | 29,6 / 27,0 | 29,9 / 29,9 |
| 3D-Dialog | 3 + `--texture-filter xbrz` | 19,9 | 29,9 |

* Ohne Fremdlast lag master hier schon nahe 30 (frueher gemessene 20-24
  bei Skala 2/3 entstehen, sobald die GX-Arbeit je Gast-Frame ueber
  33,3 ms rutscht: Fremdlast, Texturfilter). Massgeblich ist deshalb der
  Abstand zur Schwelle: GX-Befehlszeit je Gast-Frame deterministisch
  master ~34-39 ms (Skala 3), perf 27,2 ms; mit xbrz kippte master in
  Echtzeit auf 20, perf bleibt bei 30.
* Raetsel 001 (deterministisch, `fixture-raetsel1 --target 7400`, Wandrate
  im Fenster g6901-7201, GPU-gebunden; in Echtzeit treffen die Eingaben
  nicht): Skala 1 94,9 -> 105,8, Skala 2 80,1 -> 86,9 Gast-Frames/s
  (je 1 Lauf; GX dort 7,5 ms bzw. 11,1 ms je Gast-Frame).
* GPU-Auslastung im Dialog (nvidia-smi): Skala 1 26 %, Skala 3 34 %,
  mit xbrz 45 % (perf) - die GPU ist nirgends der Engpass.
* Beobachtung (nicht geaendert, offen): Im Trace kommt der P3D-Interrupt
  einer Liste ~1 ms vor dem Ende des GX-Befehls an - er wird gemeldet,
  sobald die Liste das Interrupt-Register schreibt (in `p_run_list`),
  `hw_flush_to_guest` schreibt das Ergebnis erst danach in den Gast.
  Folgebefehle der GX-Queue (DisplayTransfer) warten korrekt; liest
  Gastcode das Ziel direkt nach P3D, saehe er noch alte Bytes. (Behoben in
  Arbeitspaket 10: veroeffentlichen vor P3D, siehe "Ruecklesen bei Bedarf".)
* Mit 4 parallelen Rechenprozessen (8 Kerne) blieben bei Skala 3 beide
  nahe 30 (master 29,6, perf 29,8); die frueheren Einbrueche auf 20 kamen
  mit einem zweiten port.exe (CPU, GPU und Speicher geteilt).
* Nachtrag (ab9c48e): Einbrueche auf 3-6 Gast-fps fuer Sekunden mit
  `--fps`/`--debug` kamen nicht vom Spiel, sondern von der Statuszeilen-
  Ausgabe per GDI auf dem Swapchain-Puffer (hielt `hw_lock` ~12 ms je
  Bild, docs/FRONTEND.md). Gelegentliche weitere
  Einbrueche: folgen auf Wechsel der GPU-Leistungsstufe (P-State), der
  synchrone Ruecklesevorgang wartet den Stillstand ab (`rueck_ms` 2-3 s je
  5 s, `HLE_GXSTAT`, 058b985); Details docs/ROADMAP.md Arbeitspaket 8.

## Ruecklesen bei Bedarf (Arbeitspaket 10, 2026-11-30, Branch readback)

**Befund (Messung vor der Aenderung):** Diagnose-Experiment auf master
(Seitenschutz auf jedes Ziel nach dem Rueckschreiben, erster Zugriff mit
Funktionsname protokolliert; heute `HLE_RBTRACE`), 3D-Dialog Froenborg,
Skala 3, deterministisch:

* Figuren-Zwischenziel `0x1F112280` (512x800 RGBA8 + D16): ~2,3
  Rueckschreibungen je Gast-Frame, keine davon von der CPU gelesen - der
  naechste Zugriff ist der MemoryFill vor dem naechsten Halbbild, der das
  Ziel komplett ueberschreibt. Auf dieses Ziel entfielen ~2/3 der
  Wartezeit (`warten` je Rueckschreiben im Mittel ~18 ms in einer Phase mit
  langsamer GPU, s. u.).
* Bildschirmziel `0x1F2A2300` (240x400 bzw. 240x320): jedes Ergebnis liest
  der CPU-DisplayTransfer direkt danach (~0,1 ms nach dem Listenende).
* Eine 512x512-RGB8-Textur bei `0x1F070800` reicht mit ihren letzten
  Kachelzeilen in die ersten ~124 KB des Figurenziels; ihr Hash/Upload
  braucht diese Bytes (~3 ms nach dem Listenende).
* Titel/Menue: zusaetzlich TextureCopy/DMA (`memmove`) und der
  Schattenvergleich am Listenanfang (`memcmp`). Gastcode las in keiner Szene
  ein Renderziel.

**Umsetzung** (runtime/gpu/hw_d3d11.c "Veroeffentlichen", docs/FRONTEND.md):
Listenende und P3D veroeffentlichen nur (GPU-Kopie in Staging,
Seitenschutz); Leser melden sich (`hw_guest_access`) oder loesen per
Seitenschutz das Ruecklesen aus; MemoryFill ueber das ganze Ziel verwirft
ohne Lesen. Leser ausserhalb der seit dem Laden beruehrten Zeilen
(konservatives Zeilenband je Draw) brauchen kein Ruecklesen. Damit:
Figurenziel nie mehr gelesen ausser fuer die ueberlappende Textur,
Bildschirmziel weiter vom CPU-DisplayTransfer.

**P3D:** wird jetzt erst nach dem Veroeffentlichen gemeldet; ein Gastzugriff
danach liest per Seitenschutz das fertige Ergebnis (Selbsttest
"Asynchron" in tests/hw_selftest.c). Vorher kam P3D ~1 ms vor dem
Rueckschreiben.

**Bitgleich:** froenborg `--every 50` Skala 1 und 3 (88 Bilder + Endbild,
dazu 89 hd-Bilder) und Software-Renderer gegen master gleich; Raetsel-Lauf
siehe docs/ROADMAP.md Arbeitspaket 10.

**Messwerte** (RTX 5070 Ti, `HLE_GXSTAT`, `rueck_ms` = Warten auf die GPU je
5 s, GX = Befehlszeit des GX-Workers je Gast-Frame). Deterministisch,
froenborg bis g5050, Dialog ab g4450:

| Skala | master GX / rueck_ms | readback GX / rueck_ms |
|---|---|---|
| 1 | 28,6-32,1 ms / 500-725 | 24,9-25,1 ms / 154-177 |
| 3 | 31,3-34,4 ms / 729-972 | 28,3-28,8 ms / 582-684 |

Echtzeit (`--realtime`, je 2 Laeufe, Gast-fps aus `[port]` je 300
Host-Frames, Dialog ab g4550, Titel g1800-2500; Spiel begrenzt Dialog auf 30,
Titel auf 60):

| Szene | master Gast-fps / rueck_ms / GX | readback Gast-fps / rueck_ms / GX |
|---|---|---|
| Titel Skala 1 | 59,8 / 320-620 / 7,9-9,8 | 59,8 / 196-241 / 6,6-7,5 |
| Titel Skala 3 | 59,7-59,8 / 625-690 / 8,2-9,4 | 59,6-59,8 / 533-597 / 7,7-9,0 |
| 3D-Dialog Skala 1 | 29,9 / 351-539 / 26,3-30,0 | 29,9 / 136-154 / 23,6-24,2 |
| 3D-Dialog Skala 3 | 29,9 (Lauf b) / 582-599 / 28,4-28,8 | 29,9 / 335-364 / 25,6-25,9 |

* master Skala 3 Lauf a: ~45 s Einbruch auf 2,9-20 Gast-fps,
  `rueck_ms` 1,0-3,6 s je 5 s, GX bis 400 ms je Frame, danach wieder 29,9.
  Waehrend dieses Laufs (und master Skala 1 Lauf a) lief der port.exe des
  Nutzers (Skala 3) parallel; ob ein Leistungsstufenwechsel die Ursache war,
  ist nicht belegt (nvidia-smi nicht mitgeschrieben). In den readback-Laeufen
  (ohne Fremdprozess) trat kein Einbruch auf - kein Nachweis, dass er nicht
  mehr auftreten kann.
* Frueher am selben Tag lief die GPU zeitweise dauerhaft langsam
  (deterministisch master `rueck_ms` 3,1-3,3 s je 5 s, GX ~92 ms je Frame);
  readback dort 3,0 s und ~80 ms (Zwischenstand ohne Zeilenverfolgung):
  solange Textur und DisplayTransfer die Bytes je Halbbild brauchen, bleibt
  eine Abhaengigkeit von der GPU-Latenz.
* Rest: der CPU-DisplayTransfer liest das Bildschirmziel direkt nach dem
  Listenende (`transfer_quelle`), die RGB8-Textur ueberlappt die (beruehrten)
  Figurenzeilen (`textur`). Beides liesse sich nur mit einem
  DisplayTransfer auf der GPU (Ergebnis wiederum erst bei Bedarf lesen) bzw.
  Texturen direkt aus dem GPU-Ziel (Formatumdeutung RGBA8 -> RGB8) vermeiden;
  nicht umgesetzt.
* Raetsel 001: in Echtzeit nicht messbar (Eingaben treffen nicht, siehe
  Arbeitspaket 8); deterministisch bitgleich (docs/ROADMAP.md).

### Folgeschritt: Transfer und Textur ohne Ruecklesen (2026-11-30, Branch readback2)

**Befund vorher** (master c4d7345, `HLE_RBTRACE`, deterministisch, Dialog
g4450-5050, GPU zu der Zeit langsam: `rueck_ms` ~1,8 s je 5 s, GX ~42 ms je
Gast-Frame): je Gast-Frame ~3x `transfer_quelle` (Bildschirmziel direkt nach
dem Listenende, ~0,1 ms Abstand) und ~2x `textur` (~3 ms Abstand): die
512x512-RGB8-Textur `0x1F070800` und das Figurenziel selbst, das das Spiel
als 512x1024-RGBA8-Textur ab `0x1F112280` sampelt; dazu ~1x `memfill`.

**Umsetzung** (runtime/gpu/hw_d3d11.c, Kommentar vor `HwPub`):
* Jedes RGBA8-Farbergebnis (ganze 8x8-Kacheln) bekommt beim
  Veroeffentlichen zusaetzlich eine GPU-Kopie.
* DisplayTransfer aus einem solchen Ergebnis (gekachelt -> linear, kein
  Flip+Crop): die GPU kopiert die Quelle in eine eigene Staging-Textur, der
  Transfer wird selbst ein veroeffentlichter Eintrag ueber dem Framebuffer.
  Erst beim Lesen entstehen die Quellbytes (color_to_guest) und laeuft der
  Transfer mit demselben Kern wie bisher (`gpu_pica_display_transfer_buf`) -
  bitgleich fuer alle Formate, Mittelungen und Flip. Die Anzeige nimmt die
  GPU-Anzeigeflaeche ohne Hash, solange der Transfer aussteht; `main.c`
  dekodiert solche Bildschirme nur vor Aufnahmen.
* Texturen ueber einem ausstehenden Ergebnis (RGBA8/RGB8): die betroffenen
  Kachelzeilen rechnet ein Pixelshader Byte fuer Byte aus der GPU-Kopie
  (Umkehrung von color_to_guest) und den uebrigen Gastbytes. Weitere
  Ergebnisse im Texturbereich, die so nicht gehen (ein verzoegerter Transfer
  hinter dem Figurenziel), werden vorher gelesen.
* MemoryFill ueber Anfang/Ende eines Ergebnisses (das Bildschirmziel
  `0x1F2A2300` wird oben als 240x400, unten als 240x320 geloescht) stutzt es,
  statt es zu lesen.
* Neue Lesestelle, die vorher keine war: `main.c` las das CPU-Bild bisher
  direkt; ueber eine Seite, die der angezeigte Framebuffer mit dem naechsten
  (ausstehenden) teilt, forderte das dessen Ergebnis an. Jetzt gemeldeter
  Leser ueber die Zweitansicht.

**Bitgleich zu master:** froenborg `--every 50` Skala 1 (89/89), Skala 3
(89 + 89 hd), Software-Renderer (89/89), `fixture-raetsel1 --target 7500
--every 50` (150/150), `--repro` froenborg/raetsel1 je 89/89; M9-Werte
(rendercmp soft/hw) unveraendert (oben MAD 0,604, unten 0,002).

**Messwerte** (RTX 5070 Ti, normale GPU-Phase, kein fremder port.exe; GX =
Befehlszeit des GX-Workers je Gast-Frame, `rueck_ms` je 5 s):

| Szene | master GX / rueck_ms / Gast-fps | readback2 GX / rueck_ms / Gast-fps |
|---|---|---|
| Dialog deterministisch Skala 1 | 23,2-23,6 ms / 124-129 | 21,5-21,7 ms / 0 |
| Dialog deterministisch Skala 3 | 24,6-25,1 ms / 311-315 | 21,6-22,0 ms / 0 |
| 3D-Dialog Echtzeit Skala 1 (2 Laeufe) | 23,7-24,2 ms / 126-135 / 29,9 | 21,9-22,4 ms / 0 / 29,9 |
| 3D-Dialog Echtzeit Skala 3 (2 Laeufe) | 25,5-26,1 ms / 327-336 / 29,9 | 21,9-22,3 ms / 0 / 29,9 |
| Titel Echtzeit Skala 1 (2 Laeufe) | 7,6-9,7 ms / 559-847 / 59,8 | 5,5-6,9 ms / 330-456 / 59,8 |
| Titel Echtzeit Skala 3 (2 Laeufe) | 8,9-10,3 ms / 753-955 / 59,8 | 6,3-8,0 ms / 520-736 / 59,8 |

Dialog ab g4450 (deterministisch) bzw. g4550, Titel g1800-2500. Waehrend
eines frueheren Laufs in einer langsamen GPU-Phase (master `rueck_ms` ~1,8 s
je 5 s, GX ~42 ms) kam readback2 kurz darauf auf `rueck_ms` 46-49 und GX
~22 ms (Zwischenstand vor dem Stutzen beim MemoryFill; nicht gleichzeitig
gemessen, die GPU-Phase kann gewechselt haben).

* Review-Nachtrag: Texturen mit Zeilen aus der GPU-Kopie werden beim Lesen,
  Verwerfen und bei jedem Stutzen des Ergebnisses vollstaendig neu
  dekodiert (Hash/src beschrieben noch die alten Gastbytes; ein spaeterer
  MemoryFill auf genau diese Bytes blieb sonst unbemerkt); Selbsttests dazu.
* Rest im Dialog: ~0,5x je Gast-Frame `textur` auf dem verzoegerten
  Transfer bei `0x1F300000` (liegt im 512x1024-Texturbereich hinter dem
  Figurenziel), ~9 ms nach dem Transfer, gemessen ohne Warten; bei sehr
  langsamer GPU kann hier noch gewartet werden. Titel/Menue: weiter
  TextureCopy/DMA und der Schattenvergleich (nicht Teil dieses Schritts).

## Alpha-Ueberlagerungen: Schichten statt Batch je Ueberdeckung (Arbeitspaket 12, 2026-11-30, Branch alpha-batch)

**Befund** (Szene `bostonius`, Schiesspassage "Shoot the odd one out!" ab
~g9100, Diagnose-Build mit Zaehlern je Blendmodus, deterministisch Skala 3):
* ~1000-1500 D3D-Batches je Gast-Frame, ~95 % davon durch Ueberdeckung
  (Grund `ovl`): Shader-Blending braucht vor jedem Batch eine Momentaufnahme
  des Ziels, ein Dreieck, das ein frueheres desselben Batches ueberdeckt,
  erzwang Draw + Kopie (bei Skala > 1 doppelt). Die GPU arbeitet diese Kette
  seriell ab und laeuft der CPU davon (GX-Worker ~58 MZyklen = ~15 ms CPU je
  Frame, aber 33-65 ms belegt).
* Blendmodi der ueberdeckenden Dreiecke (je 5 s): ~85 % RGB und Alpha
  Add SrcA/1-SrcA, ~10 % RGB One/Zero mit Alpha SrcA/1-SrcA, Rest RGB
  SrcA/One bzw. RevSubtract SrcA/One (Alpha immer SrcA/1-SrcA) und Alpha
  Max SrcA/DstA. Festfunktions-Blending ist **nicht** bitgleich machbar:
  die PICA schneidet ab (floor((s*sf + d*df)/255)), D3D rundet; ein
  Ausgleich ueber einen negativen Quellterm scheitert, weil D3D die
  Shaderausgabe bei UNORM-Zielen vor dem Blending auf [0,1] klemmt. Exakt
  ginge es nur bei Zielfaktor Zero/One (Quellterm floor(p/255) im Shader),
  das deckt hier aber nur RGB, nie Alpha ab - verworfen.
* Schichten-Simulation (gleiche Zaehler): statt ~98 000-134 000
  Ueberdeckungs-Batches je 5 s nur ~36 500-58 400 Schichten (2,3-3,4x
  weniger).
* Jedes Laden eines Ziels (~340-500 je 5 s) fand gleichfoermig gefuellte
  Gastbytes vor (MemoryFill je Halbbild; Tiefe z = Maximum), Map(WRITE) der
  Tiefen-Staging-Textur wartete dabei auf die GPU (~8 ms je Laden).

**Umsetzung** (runtime/gpu/hw_d3d11.c):
* Schichten (Kommentar "Schichten" vor `HW_PEND_CAP`): Dreieck bekommt
  Schicht 1 + hoechste Schicht seiner Pixel; `pend_flush` sortiert stabil
  nach Schicht und zeichnet je Schicht mit Momentaufnahme nur ihres
  Rechtecks (erst alle Schichten nativ, dann alle intern). Je Pixel bleibt
  die Dreiecksreihenfolge erhalten, also dasselbe Ergebnis wie Einzel-Draws
  (Farbe, Tiefe, Stencil). Selbsttest Szene Y (48 ueberlappende
  Alpha-Rechtecke, Toleranz 0, 14 statt 96 Draws).
* Laden per Clear (`color_clear_value`/`depth_clear_value`): sind die
  Gastbytes periodisch mit der Elementgroesse und der Clear-Wert exakt
  (UNORM8, D16, D24 als D32_FLOAT; D24S8 nur mit Abstand), wird das Ziel
  geloescht statt dekodiert/hochgeladen - kein Map auf die Staging-Textur.
  Selbsttest Szene Z (D24S8 + Stencil, Toleranz 0). `[hwtime] geloescht`.
  Review-Nachtrag: Clear-Laden nur bei Breite/Hoehe Vielfachen von 8 (sonst
  lesen die Ladeschleifen ueber die gepruefte w*h-Flaeche hinaus).
* hw_present.c: Present ohne Warten (`DXGI_PRESENT_DO_NOT_WAIT`), dazwischen
  `hw_lock` frei; vorher hielt ein blockierendes Present (bis 138-209 ms am
  Stueck gemessen) den GX-Worker an.

**Nicht umgesetzt:** eigene Upload-Staging fuer die Tiefe (durch Clear
ueberfluessig, alle Ladungen der Passage sind Fuellungen); Ruecklesen unter
freigegebener Sperre (Entscheidungen von VEH/`hw_guest_access` muessen unter
`hw_lock` bleiben, die Wartestelle liegt mitten in `pub_resolve`).
**Restliche Wartestelle:** `[rbtrace] textur` ~14/s, 90-730 ms je 5 s bei
Skala 3: die 512x1024-RGBA8-Textur `0x1F112280` (Figurenziel samt
Bildschirmziel) reicht mit ihren letzten Kachelzeilen in den Framebuffer
`0x1F300000`, den ein verzoegerter DisplayTransfer (kind 1) beschreibt;
dafuer gibt es keinen GPU-Weg (bisher kam das Warten statt dessen im
Tiefen-Map an). Moeglicher Folgeschritt: Transfer-Ausgabe im OvPS aus einer
GPU-Kopie der Quelle rechnen.

**Messung** (RTX 5070 Ti, Echtzeit `--realtime`, `HLE_GXSTAT`, Passage
g9100-10600, je 1 Lauf; GX = belegte Zeit des GX-Workers je Gast-Frame,
`sperre_ms` = Wartezeit auf `hw_lock` aller Threads je 5 s, `rueck_ms` =
Warten beim Ruecklesen je 5 s, `[present] max_ms` = laengste gehaltene
Ausgabe in der Passage):

| Stand | Skala | Gast-fps (min je 5 s) | GX ms/Frame | sperre_ms | rueck_ms | present max_ms | GPU-Last |
|---|---|---|---|---|---|---|---|
| master | 1 | 25,9 (18,2) | 24,5 | 297 | 0 | 4 | 43 % |
| Schichten + Clear | 1 | 29,3 (27,4) | 17,0 | 48 | 10 | 40 | 27 % |
| + Present ohne Sperre (Commit) | 1 | 29,9 (29,8) | 15,3 | 32 | 6 | 0 | - |
| master | 3 | 20,7 (13,6) | 34,3 | 1146 | 0 | 0 | 69 % |
| Schichten + Clear | 3 | 28,9 (26,9) | 19,3 | 310 | 410 | 138 | 51 % |
| + Present ohne Sperre (Commit) | 3 | 29,8 (28,7) | 16,5 | 71 | 207 | 0 | - |

Spiel begrenzt auf 30. master wartete statt beim Ruecklesen im Map der
Tiefen-Staging-Textur (in `rueck_ms` nicht enthalten, Diagnose-Build ~15 ms
je Frame bei Skala 3). GPU-Last = nvidia-smi, Mittel der letzten 100 s des
Laufs. Kein fremder port.exe waehrend der Laeufe. Je ein Lauf: der
Unterschied der letzten beiden Zeilen liegt im Rahmen der Streuung; das
Present-Warten tritt selten auf (einzelne 5-s-Fenster).

**Bitgleich zu master (0a44016)**, deterministisch, alle Bilder
`--every 50` (bostonius `--every 100 --every-from 3000 --target 10600`):
| Szene | Skala 1 | Skala 3 | Software |
|---|---|---|---|
| froenborg | 89/89 (+ hd 89/89) | 89/89 (hd 84/89) | 89/89 |
| raetsel1 | 89/89 (+ hd 89/89) | 89/89 (hd 84/89) | - |
| fixture-raetsel1 `--target 7500` | 150/150 | - | - |
| bostonius | 77/77 (+ hd 77/77) | 77/77 (hd 21/77) | - |

Native Bilder (seq + Endbild) ueberall gleich. Die hd-Bilder (interne
Aufloesung, nur Anzeige) weichen bei Skala 3 an 10-16 einzelnen Pixeln von
1,7 Mio. ab: die Ueberdeckung wird nativ geprueft, zwei Dreiecke derselben
Schicht koennen sich in interner Aufloesung an der gemeinsamen Kante ein
Pixel teilen und lesen dort dieselbe Momentaufnahme (wie bisher innerhalb
eines Batches, nur fallen die Grenzen jetzt anders). Selbsttests Y/Z
(Toleranz 0) auf GPU und WARP gruen.

**Offen (Review 2026-12-01):** Die Schichten richten sich nur nach nativen
Pixelmitten. Im internen Durchgang (Skala > 1) koennen zwei Dreiecke ohne
gemeinsame native Pixelmitte sich eine interne Abtaststelle teilen; liegt
das spaetere in einer niedrigeren Schicht, wird es intern zuerst gezeichnet
(Farbe und Tiefe der hd-Oberflaeche falsch; natives Ergebnis unberuehrt).
Versuch: native Pixel auch dann als abgedeckt zaehlen, wenn eine interne
Abtaststelle darin liegt (Test "Schichten Skala 2" in hw_selftest.c gruen,
mit dem jetzigen Stand rot). Das ist korrekt, aber zu grob: Dreiecke mit
gemeinsamer Kante (z. B. die zwei Haelften jedes Rechtecks) teilen dann
native Pixel, die Schichten vervielfachen sich, Echtzeit bostonius Skala 3
nur noch 20,1-20,3 Gast-fps (GX-Worker 98-109 MZyklen je Frame statt ~55).
Richtige Abhilfe: Abdeckung in interner Aufloesung je Abtaststelle fuehren
(zweites Feld w*s x h*s); Kosten nicht gemessen. Entwurf und Test liegen
unversioniert im Worktree unter scratch/review-a/. Arbeitspaket 13: umgesetzt
und gemessen, zu teuer (Branch `gpu-rest-hires`, "GPU-Restarbeiten" unten).

## GPU-Restarbeiten (Arbeitspaket 13, 2026-12-02, Branch gpu-rest)

### Teil B: Texturen ueber verzoegerten DisplayTransfers

**Befund** (Diagnose-Build, `HLE_RBTRACE`, bostonius deterministisch): das
verbliebene `[rbtrace] textur` (bostonius ~100-190 je 5 s ab ~g5600, im
3D-Dialog ~0,5x je Gast-Frame) ist immer dieselbe Lage: die
512x1024-RGBA8-Textur `0x1F112280` (Figurenziel samt Bildschirmziel)
ueberlappt mit ihren letzten Kachelzeilen nur den verzoegerten
DisplayTransfer (kind 1) ins Bild `0x1F300000` (240x400 RGBA8 -> RGB8, Flip,
Flags `0x1001`); kein ausstehendes Ziel dabei. tex_pub_probe kannte dafuer
keinen GPU-Weg und las den Transfer zurueck (Warten auf das Ziel der Liste).

**Umsetzung** (runtime/gpu/hw_d3d11.c, OvPS, `tex_pub_probe`, `xfer_publish`):
* Ein verzoegerter DisplayTransfer mit RGBA8-Eingang bekommt zusaetzlich eine
  GPU-Kopie seiner Quelle (`gp`, wie die Ziele).
* OvPS rechnet ausser Fenster A (Ziel) ein Fenster B: die Bytes des
  Transferziels wie `gpu_pica_display_transfer_buf` (Ausgabepixel ->
  Quellpixel mit Flip/Mittelung 1x1, 2x1, 2x2, Kodierung RGBA8/RGB8/RGB565/
  RGB5A1/RGBA4); nicht beschriebene Bytes und alles andere aus den
  Gastbytes. Konstanten in einem eigenen Puffer (b1).
* tex_pub_probe waehlt hoechstens ein Ziel (A) und einen Transfer (B); nur
  weitere Ergebnisse im Texturbereich werden vorher gelesen (bisher: alles,
  sobald ein Transfer dabei war). Der Texturslot merkt sich beide Quellen
  (`ov_id2/ov_ver2`); Lesen/Verwerfen/Stutzen eines Transfers meldet die
  Texturen ab (pub_post/pub_trim wie bei Zielen).
* Selbsttest "Transfer-Textur" (tests/hw_selftest.c): sechs Faelle
  (Formate, Mittelung, Flip, Textur ueber Ziel und Transfer zugleich) gegen
  den synchronen Ablauf, bitgleich, Quelle und Ziel bleiben ungelesen;
  absichtlich eingebaute Fehler (Flip, Mittelung, RGB565) schlagen an.

**Ergebnis:** `textur` im 3D-Dialog 0, in bostonius bis g10600 einmal n=4
(sonst 0; der Rest: eine Textur ueber mehreren Zielen/Transfers zugleich).

**Titel/Menue (Punkt 3 aus ROADMAP 10), untersucht, nicht umgesetzt:** das
`transfer_quelle`-Lesen (deterministisch ~260-500 je 5 s, 2,4-3,8 s Warten,
Echtzeit laut WP10 ~330-740 ms je 5 s) kommt von einem TextureCopy
(Flags `0xC`) des Bildschirmziels `0x1F2A2300` (240x400, 0x5DC00 Bytes) in
einen 256 Pixel breiten Puffer ab `0x1F52DC00` (Ausgabe 0x1E00 Bytes je
Kachelzeile + 0x200 Luecke). Direkt danach liest ein DisplayTransfer
(gekachelt -> gekachelt `0x20`, 2x2-Mittelung, 256x512 ab `0x1F511A00`) diese
Bytes samt davor liegender Gastbytes, ein zweiter halbiert noch einmal
(128x256 -> 64x128), danach Texturen (Glanz/Unschaerfe). Versuch: TextureCopy
verzoegert wie der DisplayTransfer (eigener Eintrag, Kern auf Puffern) -
bitgleich (Selbsttests), aber das Lesen wandert nur zum folgenden
DisplayTransfer (`transfer_quelle` gleich oft, Warten gleich), weil dessen
Quelle teils ein Transfer, teils Gastbytes ist. Ohne Ruecklesen ginge es nur,
wenn die ganze Kette (TextureCopy, zwei DisplayTransfers mit gemischter
Quelle, Texturen) auf der GPU liefe (Bytepuffer auf der GPU statt Ziele).
Titel laeuft mit 60 Gast-fps und ~6 ms GX je Frame; verworfen.

### Messung (Echtzeit, Sperre `scratch/measure.lock`)

RTX 5070 Ti, `--realtime`, `HLE_GXSTAT=1 HLE_RBTRACE=1`, je 1 Lauf, master
(ceb3c33) und Teil B abwechselnd; Fenster bostonius g9100-10600, 3D-Dialog
froenborg g4550-6000, Titel g1800-2500 (nur zwei 5-s-Fenster). Gast-fps =
Mittel (Minimum) je 5 s, GX = belegte Zeit des GX-Workers je Gast-Frame,
`sperre_ms`/`rueck_ms` = Mittel je 5 s, `textur` = gelesene Texturen
(Anzahl / Warten) im ganzen Fenster. Waehrend der Laeufe kein fremder
port.exe und kein Bau (Prozessliste vor/nach jedem Lauf).

| Szene | Stand | Gast-fps | GX ms | sperre_ms | rueck_ms | present max_ms | `textur` |
|---|---|---|---|---|---|---|---|
| bostonius Skala 3 | master | 29,9 (29,8) | 16,2 | 49 | 152 | 0 | 678 / 1987 ms |
| bostonius Skala 3 | B | 29,9 (29,8) | 15,9 | 39 | 0,3 | 12 | 2 / 3 ms |
| bostonius Skala 1 | master | 28,8 (27,4) | 17,3 | 279 | 288 | 0 | 612 / 3324 ms |
| bostonius Skala 1 | B | 29,9 (29,8) | 15,5 | 32 | 0 | 0 | 2 / 0 ms |
| 3D-Dialog Skala 3 | master | 28,0 (27,4) | 27,9 | 318 | 311 | 0 | 775 / 3181 ms |
| 3D-Dialog Skala 3 | B | 29,9 (29,8) | 24,7 | 59 | 0 | 0 | 0 |
| Titel Skala 1 | master | 46,7 (44,8) | 12,0 | 897 | 1265 | 0 | (`transfer_quelle` 1376 / 2727 ms) |
| Titel Skala 1 | B | 52,8 (49,2) | 9,4 | 406 | 764 | 0 | (`transfer_quelle` 1361 / 2945 ms) |

Weitere master-Laeufe bostonius Skala 3 am selben Tag: 29,9 (29,8) bzw. 24,8
(21,1) Gast-fps mit 494 `textur`-Lesungen und 15,3 s Warten - je nachdem, wie
schnell die GPU gerade antwortet; mit B 29,9 (29,9) bei `rueck_ms` 0,5. Der
Titel bleibt bei den gleichen `transfer_quelle`-Lesungen (nicht Teil der
Aenderung, siehe oben); die Titel-Gast-fps dieser zwei Fenster liegen unter
den 59,8 frueherer Messungen (anderes Fenster/Auswertung; nicht untersucht)
und taugen nur zum Vergleich master/B.

### Teil A: Schichten je interner Abtaststelle - korrekt, aber zu teuer

**Befund** (Review WP12, "Offen" oben): die Schicht eines Dreiecks hing nur
an nativen Pixelmitten; im internen Durchgang (Abtastung bei (k+0,5)/s)
konnten zwei Dreiecke ohne gemeinsame native Pixelmitte sich eine
Abtaststelle teilen und in falscher Reihenfolge (bzw. aus derselben
Momentaufnahme) gezeichnet werden. Selbsttest "Schichten Skala 2/3"
(Streifen mit nur intern geteilten Abtaststellen, ein Splitter ohne native
Pixelmitte, 160 Zufallsdreiecke) gegen Einzel-Draws: master 32 bzw. 48
(Streifen) und 20 bzw. 68 (Zufall) falsche Abtaststellen, Gastbild gleich.

**Unabhaengige Referenz fuer hd-Bilder:** ein Wegwerf-Build, der jedes
Dreieck mit Shader-Blending in eine eigene Schicht ueber das ganze Ziel legt
(= Einzel-Draws: vor jedem Dreieck eine Momentaufnahme, die Reihenfolge je
Abtaststelle ist die der D3D-Draws). Hochskalierte Software-Bilder sind keine
Referenz (anderes Raster), master auch nicht. Gegen diese Referenz (Skala 3,
`--every 50`): master hd froenborg 59/89, raetsel1 59/89, titel 34/51,
froenborg Skala 2 59/89, bostonius (bis g8400, der Rest war im Zeitlimit zu
langsam) 20/55 gleich; die Abweichungen (2-798 Pixel je Bild) sind genau die
Reihenfolgefehler.

**Umsetzung** (Branch `gpu-rest-hires`, nicht in `gpu-rest`): bei Skala > 1
fuehrt cov_layer zusaetzlich die Abdeckung der internen Abtaststellen in den
skalierten Rasterregeln; Schicht = 1 + Maximum beider, die Momentaufnahme
des internen Durchgangs deckt beide Rechtecke ab. Damit hd gleich der
Referenz (Stufe 1): froenborg, raetsel1 (je 89/89), titel 51/51, froenborg
Skala 2 89/89, bostonius 55/55; Stufe 2 in bostonius Skala 3 bildgleich zu
Stufe 1 (77/77); native Bilder unveraendert bitgleich. Stufen:
1. volles Feld w*s x h*s (wie gewuenscht),
2. kompakt je nativem Pixel: "voll" abgedeckte Pixel nur als Merkbit im
   nativen Feld (deckt ein Dreieck alle s*s Stellen, liegt die native Mitte
   >= 1/(2s) Pixel innerhalb seiner Kanten), Kantenpixel als Maske der
   Stellen + hoechste Schicht; Zeilenspannen ohne Division je Zeile,
   Zeilenmaxima zum Ueberspringen, Kantenpixel der Abfrage fuer das
   Markieren gemerkt.
Zehntausende Zufallsdreiecke (201 Saaten, Skala 2-4, WARP) gegen Einzel-Draws:
volles Feld 8, kompakte Form 4 einzelne Abtaststellen anders - Faelle, in
denen das Rastermodell (16.8-Einrasten) und D3D an einer Kante auseinander
liegen; derselbe Test zeigt das auch fuer den nativen Durchgang von master
(eine Saat, Gastbild anders als Einzel-Draws). Nicht weiter verfolgt.

**Kosten** (bostonius Schiesspassage g9200-10600, Skala 3, GX-Worker
MZyklen je Gast-Frame, deterministisch, ohne andere Last):

| Stand | MZyklen/Frame |
|---|---|
| master | 60,6 (mit -O2: 59,2) |
| volles Feld | 125,6 |
| kompakte Form (Endstand) | 104,0 (mit -O2: 103,7) |
| nur Einrichten + Zeilenspannen | 73,7 |

Echtzeit (Sperre, je 1 Lauf): Endstand samt Teil B 20,9 Gast-fps (Minimum je
5 s 9,6), GX 44 ms/Frame; Stufe davor 22,3 Gast-fps; Teil B allein 29,9.
Die Passage hat ~12 000 verfolgte Dreiecke je Gast-Frame mit im Mittel ~13
nativen Zeilen; die Mehrkosten liegen in der Arbeit je Zeile und je
Kantenpixel (Masken), nicht in grossen Flaechen, und -O2 aendert nichts. Das
Abnahmeziel (~30 Gast-fps bei Skala 3) ist so nicht erreichbar; der Stand
bleibt auf dem Branch. Moegliche Wege: Rasterizer Ordered Views (D3D11.3,
Reihenfolge je Abtaststelle auf der GPU statt Schichten) oder die
Abtaststellen-Abdeckung nur fuer Batches, deren interner Durchgang ueberhaupt
gezeichnet wird und die sich intern ueberlappen koennen.

## CPU-Laufzeit: Profil, Optimierungsstufe, Shader-Interpreter (Arbeitspaket 14, 2026-12-02, Branch cpu-perf)

**Profil (master ceb3c33, Sampling je Thread mit Quelldatei je Funktion,
deterministisch; aktive Samples ohne Wartefunktionen):**

| Szene | gen_boot (Gastcode) | cpu-Runtime (arm_*) | VS-Interpreter | gpu.c sonst | hw_d3d11.c | Treiber/System |
|---|---|---|---|---|---|---|
| froenborg (Dialog, bis g5400) | 3,3 % | 3,9 % | 21,9 % | 7,2 % | 23,5 % | ~31 % |
| bostonius Skala 3 | 4,5 % | 6,3 % | 23,9 % | 9,8 % | 21,0 % | ~25 % |
| raetsel1 | 3,7 % | 4,2 % | 12,4 % | 7,3 % | 22,5 % | ~40 % |
| titel | 3,6 % | 5,5 % | 8,8 % | 7,3 % | 20,0 % | ~45 % |

  Rest: `memcmp`/`memcpy` (compiler_rt, ueberwiegend aus `hw_d3d11.c`),
  Kernel/HLE, Audio. Gemessen mit `scene.py --profile`-Sampler, je Funktion
  per dbghelp-Zeileninfo einer Quelldatei zugeordnet (Wegwerfskript
  `scratch/prof.py`); "Treiber/System" = Funktionen ohne Quelldatei
  (ntdll, nvwgf, d3d11).
* Der recompilierte Gastcode samt CPU-Helfern ist nirgends der Engpass
  (zusammen 7-11 % der aktiven Zeit; Echtzeit: alle Gast-Threads zusammen
  ~3 % eines Kerns). Recompiler-Codegen-Aenderungen sind damit nicht
  gerechtfertigt. Einzige Auffaelligkeit: `arm_par8` (SIMD-Bytes, nicht
  inline) macht ~40 % eines kurzlebigen Gast-Threads aus, der neben
  `y2r` laeuft (Filmdekodierung); nicht geaendert.
* Kritischer Pfad ist der GX-Worker: froenborg Dialog aktiv ~47 %
  `hw_d3d11.c` (`cov_row_span` 18 %, `hw_triangles` 17 %, `memcmp` 10 %),
  16 % VS-Interpreter (`p_shader_run` 11,6 %, `p_out_vertex` 3,4 %), 14 %
  sonst `gpu.c` (Clipping, Dreiecks-Setup). Die VS-Worker (Raster-Pool)
  rechnen den Rest des Vertex-Shadings parallel. Echtzeit (CPU-Zeit je
  Thread, Skala 3): froenborg GX-Worker 67 %, Raster-Pool 47 % eines Kerns;
  bostonius 41 % bzw. 22 %.
* Die groessten verbleibenden CPU-Posten liegen in `hw_d3d11.c`
  (Abdeckung/Schichten, Zustandsvergleiche) - nicht Teil dieses Pakets
  (parallel Arbeitspaket 13).

**Optimierungsstufe -O1 -> -O2: wirkungslos.** `zig cc` bildet -O1, -O2
und -O3 alle auf ReleaseFast ab und ruft clang mit `-O2` auf (`zig cc
-###`; -O0 waere Debug mit UBSan). port.exe aus -O1 und -O2 (inkl.
gen_boot.o neu uebersetzt, 557 s) unterscheiden sich nur in 20 Bytes
(Zeitstempel/PDB-Kennung). `tools/build.py` steht jetzt auf `-O2` (gleiche
Ausgabe, ehrliche Angabe). Damit gibt es keine neue UB-Angriffsflaeche
durch hoehere Stufen; -fno-strict-aliasing/-fwrapv nicht noetig. Hinweis:
`zig cc` baut fuer den Prozessor des Bau-Rechners (hier znver4, mit FMA)
und clang zieht mit `-ffp-contract=on` `a * b + c` innerhalb eines
Ausdrucks zu FMA zusammen (z. B. Viewport-Abbildung in `p_raster_tri`).
Auf einem Rechner ohne FMA gebaut koennen Bilder daher minimal anders
ausfallen - bestehend, nicht geaendert.

**Vertex-Shader-Interpreter vorab dekodiert und 4-fach (SSE):**
`p_vs_prepare` dekodiert Programm + Swizzles einmal je Programmstand
(Gueltigkeit per memcmp von `code_words` Woertern und den 128
adressierbaren Swizzles, je Draw im aufrufenden Thread), `p_vs_execute_dec`
fuehrt mit vorab bestimmten Quellen/Zielen, Selektoren, Masken und
Negation aus; ADD/MUL/MAD/MAX/MIN/SGE/SLT/MOV vierfach mit
`mulps/addps/maxps/minps` (komponentenweise dieselbe IEEE-Operation; maxps
liefert genau `a > b ? a : b`), DP-Summen skalar in derselben Reihenfolge.
Flusskontrolle unveraendert (Kopie). Genutzt nur fuer die
Vertex-Shading-Jobs der Draws (`p_vs_batch`); GS, Immediate-Modus und der
serielle Pfad bleiben beim Referenz-Interpreter, `tests/vs_test.py`
vergleicht beide.

* NaN-Nutzlast: Treffen zwei NaN-Operanden aufeinander, liefert x86 die
  NaN des ersten Maschinenoperanden; welcher das ist, waehlt der Compiler
  (kommutativ). Der unveraenderte Referenz-Interpreter liefert mit -O0 und
  -O2 uebersetzt an 29 von 12,3 Mio. Ausgabewerten (Zufallsprogramme,
  `scratch/vsref.c`) andere NaN-Bits - die Nutzlast war also nie
  festgelegt. `vs_selftest.c` vergleicht deshalb bitgleich ausser "beide
  NaN" (gezaehlt und ausgegeben), alle anderen Werte bitgleich.
* Mikro-Benchmark mit den echten Programmen aus froenborg (5 Programme,
  Uniforms/Attribute aus dem Lauf, gewichtet mit 27 Mio. Vertices):
  752 -> 508-530 ns je Vertex (x1,42-1,51). Gezaehlt: das schwerste
  Programm hat 132 Befehle, davon 52 DP3/DP4, 24 relativ adressiert.
  Verworfen: Schreibmaske verzweigungsfrei per Blend (x1,32, langsamer);
  `p_out_vertex` mit einmal je Draw gebauter Semantik-Tabelle (10,0 ->
  9,4 ns je Vertex, nicht der Rede wert).

**Messung master (ceb3c33) gegen Branch**, abwechselnd je Lauf (A/B/B/A...),
je Lauf eigene Messsperre; der zweite Agent (Arbeitspaket 13) liess
waehrenddessen zeitweise Bildvergleichslaeufe laufen, deshalb streuen
Wandzeiten stark. Robust: CPU-Zyklen des GX-Workers je Gast-Frame
(`HLE_GXSTAT`, `QueryThreadCycleTime`) und CPU-Zeit je Thread
(`GetThreadTimes`, Rolle = Startfunktion des Threads). Je 3 Laeufe, Mittel
(Einzelwerte):

| Messung | master | Branch |
|---|---|---|
| froenborg deterministisch bis g5400: Wandzeit | 244,6 s (243-248) | 198,0 s (163-247) |
| dto. GX-Worker MZyklen/Gast-Frame (Dialog g4500-5400) | 97,0 (95,4-98,8) | 90,5 (88,9-93,6) |
| froenborg Echtzeit Skala 3 (g4500-5600): Gast-fps (min je 5 s) | 30,0 (28,2) | 30,0 (28,2) |
| dto. GX ms/Frame, MZyklen/Frame | 25,0 / 94,6 | 23,2 / 88,3 |
| dto. CPU-Zeit (Kern-%): gesamt / GX-Worker / Raster-Pool / Gast-Threads | 132 / 68 / 48 / 3,5 | 115 / 63 / 36 / 3,1 |
| bostonius Echtzeit Skala 3 (g9100-10600): Gast-fps (min je 5 s) | 29,8 (28,1) | 30,0 (28,0) |
| dto. GX ms/Frame, MZyklen/Frame | 17,0 / 57,3 | 16,8 / 56,2 |
| dto. CPU-Zeit: gesamt / GX-Worker / Raster-Pool / Gast-Threads | 83 / 42 / 22 / 3,4 | 77 / 40 / 16 / 3,6 |

* Spiel begrenzt beide Szenen auf 30 Gast-fps; der Gewinn ist Abstand zur
  33-ms-Schwelle (froenborg GX -1,8 ms je Gast-Frame) und ~17 bzw. ~7
  Prozentpunkte eines Kerns weniger CPU-Zeit. `[perf]`-Bloecke: die
  deterministische Blockzahl ist fest (froenborg ~318,4 Mio.), Bloecke/s
  folgen daher nur der Wandzeit (master ~1,30, Branch ~1,61 Mio./s, mit
  obiger Streuung).
* Bilder: native Bildfolgen bitgleich zu master (`--every 50`):
  froenborg 89/89, raetsel1 89/89, bostonius Skala 1 230/230 und Skala 3
  230/230, titel 51/51, fixture-raetsel1 `--target 7500` 150/150,
  Software-Renderer froenborg 89/89. `--repro` froenborg und raetsel1 je
  89/89. Frontier 10/10, keine Divergenz, 0 Patches.
* Bau: gen_boot.c unveraendert (Uebersetzung 557 s, gleiche Befehlszeile
  wie bisher), port.exe 31 150 080 -> 31 158 272 Byte.

## Daily Puzzle / SpotPass-Download (2026-11-27, Branch boss-service, in master a2984da)

Weg: Titel -> Bonuses (Slot waehlen) -> Daily Puzzle -> Begruessung
weitertippen -> Download -> OK! (Szene `daily-puzzle`). Ablauf des Spiels:
SMDH-Icon aus dem eigenen ExeFS lesen (`OpenArchive(3)` + binaerer Pfad
`{2,"icon"}`, 0x36C0 Byte; die Funktion `fn_00211CEC` ruft bei fehlgeschlagenem
OpenArchive `err:f E0A046DA` an `0x212FD0` - das war der gemeldete Absturz),
BOSS-ExtData `0xA86` anlegen, boss:U `InitializeSession`,
`GetNsDataIdList(0x00010008)`, 21 x `SendProperty`, `RegisterImmediateTask`,
dann ac:u `ConnectAsync`. Ohne Netz: `GetConnectResult` Fehler, ac
`GetLastErrorCode`, Fehler-Applet 0x406 (Request/Response, Start, WakeupByExit),
danach DSP-Komponente neu laden und eine eigene Fehlermeldung mit
Bestaetigungsknopf. Das Datum oben (01/01/1900) zeigt das Spiel schon vor dem
Download (keine Daten vorhanden).

## Lupenmodus (Untersuchung)

Lupe auf dem oberen Bildschirm, vom Spielskript gesteuert (Touchscreen =
Touchpad, kurzes Antippen untersucht). Knoten-Schluessel `0x81FBB1B2`,
Position f32 bei Knoten `+0x364/+0x368`, je Spielframe Native `0x00177370`
mit diesem Schluessel (Knotensuche `0x0027E7F8`, Ruecksprung
`0x001773A8`); Position setzen ueber Native `0x00186400` ->
`0x0027E7E8`. Befund und Nachweis: docs/MODDING.md, "Beispiel-Mod Lupe";
genutzt in `mods-examples/magnifier-mouse`.
