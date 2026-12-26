"""Gate vor jedem Commit.

  python tools/check.py            # Core-Tests + Build (nur Geaendertes) + Frontier
  python tools/check.py --full     # build/ vorher leeren, alles neu erzeugen und uebersetzen
  python tools/check.py --quick    # nur Tests, kein Build/Lauf

Frontier darf nicht unter den letzten Eintrag in docs/ROADMAP.md fallen.
"""
import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def step(name, cmd, timeout=1800):
    print("==", name)
    p = subprocess.run(cmd, cwd=str(ROOT), timeout=timeout)
    if p.returncode != 0:
        print("FEHLGESCHLAGEN:", name)
        sys.exit(1)


def roadmap_services():
    text = (ROOT / "docs" / "ROADMAP.md").read_text(encoding="utf-8")
    rows = re.findall(r"^\|\s*\d{4}-\d{2}-\d{2}\s*\|[^|]*\|\s*(\d+)/\d+\s*\|", text, re.M)
    return int(rows[-1]) if rows else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--full", action="store_true")
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--min-services", type=int, default=None,
                    help="Mindestwert statt letzter ROADMAP-Zeile (nur fuer bewusst erlaubte Rueckschritte)")
    a = ap.parse_args()
    py = sys.executable
    # Recompiler- und Runtime-Selbsttests liegen im Core (HW-Test auf WARP).
    step("Core-Selbsttests", [py, "core/tools/check.py"])
    step("IMGC-Dekoder", [py, "tools/test_imgc_c.py"])
    if a.quick:
        print("OK (quick)")
        return
    # Der Core uebersetzt nur Geaendertes; --full erzwingt alles.
    if a.full:
        shutil.rmtree(ROOT / "build", ignore_errors=True)
    step("Build", [py, "tools/build.py"])
    step("Tool-Selbsttest", [py, "tools/selftest_tools.py"])
    need = roadmap_services() if a.min_services is None else a.min_services
    step("Frontier >= %d Dienste" % need, [py, "tools/frontier.py", "--min-services", str(need)])
    print("OK")


if __name__ == "__main__":
    main()
