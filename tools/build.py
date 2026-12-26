"""Baut out/port.exe mit dem Core (Submodul core/). Der Spielordner ist die Repo-Wurzel.

  python tools/build.py              # komplett; uebersetzt nur, was sich geaendert hat
  python tools/build.py --no-gen     # nur Runtime und Linken
  python tools/build.py --pristine   # ohne Code-Patches (zeigt, was die Workarounds verdecken)
  python tools/build.py --prepare    # Spieldaten vorher neu aus dem Dump entpacken
  python tools/build.py --game DIR --rom D.3ds   # Builder-Paket (tools/builder.py)

Schritte:
 1. core/tools/prepare.py       Dump -> out/ (nur beim ersten Mal oder mit --prepare)
 2. tools/workarounds/apply.py  code.bin -> out/exefs/code_decomp.bin (+ Patches)
 3. core/tools/build.py         Recompiler -> C -> out/port.exe
"""
import argparse
import os
import subprocess
import sys

import corepath

TOOLS = os.path.dirname(os.path.abspath(__file__))


def run(script, *args):
    # Ausgabe geht durch (Fortschritt fuer tools/builder.py).
    p = subprocess.run([sys.executable, "-u", script] + list(args))
    if p.returncode != 0:
        raise SystemExit("FEHLER: %s" % os.path.basename(script))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--no-gen", action="store_true")
    ap.add_argument("--pristine", action="store_true")
    ap.add_argument("--prepare", action="store_true")
    ap.add_argument("--game", default=corepath.ROOT, help="Spielordner mit game.json und seeds.txt")
    ap.add_argument("--rom", help="Dump (Standard: die .3ds im Spielordner)")
    ap.add_argument("--exe", help="andere Ausgabedatei, z. B. waehrend das Spiel laeuft")
    a = ap.parse_args()
    game = os.path.abspath(a.game)
    exefs = os.path.join(game, "out", "exefs")

    if a.prepare or not os.path.exists(os.path.join(game, "out", "segments.json")):
        run(os.path.join(corepath.CORE_TOOLS, "prepare.py"), "--game", game,
            *(["--rom", os.path.abspath(a.rom)] if a.rom else []))
    if not a.no_gen:
        run(os.path.join(TOOLS, "workarounds", "apply.py"),
            "--code", os.path.join(exefs, "code.bin"),
            "--out", os.path.join(exefs, "code_decomp.bin"), *(["--none"] if a.pristine else []))
    run(os.path.join(corepath.CORE_TOOLS, "build.py"), "--game", game,
        *(["--no-gen"] if a.no_gen else []), *(["--exe", os.path.abspath(a.exe)] if a.exe else []))


if __name__ == "__main__":
    main()
