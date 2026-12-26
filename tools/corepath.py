"""Pfade zum gemeinsamen Core (Git-Submodul core/) fuer die Layton-Werkzeuge.

Recompiler, Runtime und deren Selbsttests liegen im Core
(https://github.com/Mujaca/3DS-Recomp-Core). `import corepath` macht das
Paket `recomp` importierbar; core_module() laedt ein Core-Werkzeug.
"""
import importlib.util
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORE = os.path.join(ROOT, "core")
CORE_TOOLS = os.path.join(CORE, "tools")
RUNTIME = os.path.join(CORE, "runtime")

if not os.path.isfile(os.path.join(CORE_TOOLS, "build.py")):
    raise SystemExit("FEHLER: Submodul core fehlt: git submodule update --init core")
if CORE_TOOLS not in sys.path:
    sys.path.append(CORE_TOOLS)      # hinten: gleichnamige Werkzeuge hier gehen vor


def core_module(name):
    """core/tools/<name>.py laden, auch wenn es hier ein gleichnamiges Skript gibt."""
    spec = importlib.util.spec_from_file_location("core_" + name, os.path.join(CORE_TOOLS, name + ".py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def gen_objects(build_dir=os.path.join(ROOT, "build")):
    """Objektdateien des uebersetzten Spielcodes (core/tools/build.py)."""
    d = os.path.join(build_dir, "obj")
    objs = sorted(os.path.join(d, n) for n in (os.listdir(d) if os.path.isdir(d) else [])
                  if n.startswith("gen_") and n.endswith(".o"))
    if not objs:
        raise SystemExit("build/obj/gen_*.o fehlen - zuerst 'python tools/build.py'")
    return objs
