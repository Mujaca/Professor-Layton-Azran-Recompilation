"""Builder fuer Endnutzer (Arbeitspaket 6): prueft den Dump und baut port.exe.

  python tools/builder.py check <dump.3ds>
  python tools/builder.py build <dump.3ds> --game <ordner> [--keep-build]
  python tools/builder.py prepare [--rom <dump.3ds>] --game <ordner>

Wird im Builder-Paket von LaytonAzran.exe (tools/starter/starter.c) mit
dem eingebetteten Python aufgerufen, funktioniert aber genauso im Repo.
`build` legt unter <ordner> dasselbe Layout an wie das Repo
(<ordner>/out/port.exe, out/exefs/, out/romfs/, out/romfs_image.bin), damit
port.exe unveraendert laeuft (Datenpfade relativ zu <ordner>, siehe
core/runtime/main.c data_root_fallback). Zwischenstaende (gen_boot.c, Objektdateien,
zig-Cache) liegen in <ordner>/build und werden nach Erfolg geloescht.

Der Dump wird nur gelesen, nie kopiert oder veraendert.

`prepare` ist der Einrichtungsschritt fuer RecompLauncher (recomplauncher.json,
docs/TOOLS.md): baut nur, wenn sich etwas geaendert hat, und kommt nach dem
ersten Mal ohne Dump aus (entpackte Daten bleiben in <ordner>/out). Zwei
Marken in <ordner>: built.txt (Schluessel der fertigen port.exe) und
out/extracted.txt (vollstaendig entpackter Dump); beide werden vor der Arbeit
geloescht und erst danach geschrieben, ein Abbruch sieht also nie fertig aus.
Ausgabe: `progress <0..1> <Text>`, `wrong-input game <Grund>`, Fehlertext zuletzt.

Ausgabeprotokoll fuer den Starter (eine Zeile je Ereignis, UTF-8):
  @step <n>/<m> <Text>   neuer Schritt
  @progress <0..100>     Gesamtfortschritt
  @error <Text>          Fehlermeldung fuer den Nutzer (englisch), danach Exit != 0
  @done <port.exe>       fertig
Alle anderen Zeilen sind Log.

Meldungen fuer den Nutzer sind englisch (Paket fuer Endnutzer).
"""
import argparse
import collections
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import threading
import time

TOOLS = os.path.dirname(os.path.abspath(__file__))
WINDOWS = os.name == "nt"
PORT = "port.exe" if WINDOWS else "port"          # wie OUTPUT in core/tools/build.py
OBJ = "obj" if WINDOWS else "obj-linux"
SDL = "libSDL3.so.0"     # liegt im Linux-Paket unter lib/, port sucht sie neben sich

# --- Kennung der unterstuetzten Ausgaben (EUR-Module) -------------------------
# Programm-ID und Produktcode stehen unverschluesselt im NCCH-Kopf (0x118,
# 0x150). In Europa ist jede Sprache ein eigenes Modul. An den Dumps AL6P und
# AL6D geprueft: der entpackte Code ist bis auf ein Byte gleich, die Nummer der
# Sprache in `mov r1, #n` (LANG_OFFSET); sie waehlt lt6_uk.fa, lt6_ge.fa, ...
# seeds.txt und alle Adressen im Repo gelten deshalb fuer jede Ausgabe, deren
# Code ohne dieses Byte CODE_MASKED_SHA256 ergibt. sha256 = Pruefsumme des
# (komprimierten) ExeFS-.code, None = noch kein Dump getestet. Kein
# Spielinhalt, nur Pruefsummen.
Edition = collections.namedtuple("Edition", "program_id language sha256")
EDITIONS = {
    "CTR-P-AL6P": Edition(0x00040000000F3000, "English",
                          "d662bc3649ad7d6781b0fb9f93e5649e84211342a7a65e02770128c8bf07fad4"),
    "CTR-P-AL6D": Edition(0x00040000000F3100, "German",
                          "b3e7df10e373ec0dc050c8e0da0d4de1564ec1f6dc788bcbee3190501670faa8"),
    "CTR-P-AL6F": Edition(0x00040000000F3200, "French", None),
    "CTR-P-AL6S": Edition(0x00040000000F3300, "Spanish", None),
    "CTR-P-AL6I": Edition(0x00040000000F3400, "Italian", None),
    "CTR-P-AL6H": Edition(0x00040000000F3500, "Dutch", None),
}
DEFAULT_PRODUCT = "CTR-P-AL6P"       # game.json im Repo
LANG_OFFSET = 0x100B80 - 0x100000
CODE_MASKED_SHA256 = "24345c40223d8607d579eaad86b9f83b612056576f73ad8e1f954ccfb8369c65"
GAME_PREFIX = "CTR-P-AL6"
REGION_NAMES = {"E": "North American", "J": "Japanese", "K": "Korean",
                "C": "Chinese", "W": "Taiwanese"}
NOCRYPTO = 0x04          # NCCH-Flag 7, Bit 2
MIN_FREE = 3 << 30       # RomFS-Dateien + Abbild + Zwischenstaende (~2.3 GiB)
MIN_FREE_REBUILD = 1 << 30   # Spieldaten sind schon entpackt
# Alles, was port.exe bestimmt (relativ zur Paket-/Repo-Wurzel). Aendert sich
# nichts davon, baut `prepare` nach einem Update nicht neu.
BUILD_INPUTS = ["game.json", "menu.json", "seeds.txt", "tools/build.py", "tools/workarounds",
                "core/tools/build.py", "core/tools/prepare.py", "core/tools/recomp",
                "core/tools/icon.py", "core/tools/menu_theme.py", "core/tools/upscale/apply.py",
                "core/runtime", "core/third_party/lua", "core/third_party/vulkan",
                "core/third_party/SDL3"]
GEN_SHARE = 0.33         # Anteil des Recompilers am dritten Schritt (gemessen)


class DumpError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code
        self.message = message


def _u32(b, off):
    return struct.unpack_from("<I", b, off)[0]


def masked_sha256(raw):
    """SHA-256 des entpackten Codes ohne das Sprachbyte; '' wenn unlesbar."""
    from pyctr.type.exefs import decompress_code
    try:
        code = bytearray(decompress_code(raw))
        code[LANG_OFFSET] = 0
    except Exception:                    # kaputte Daten: jede Ausnahme heisst "passt nicht"
        return ""
    return hashlib.sha256(code).hexdigest()


def code_ok(raw, product):
    """Ist raw (ExeFS-.code) der bekannte Code dieser Ausgabe?"""
    ed = EDITIONS.get(product)
    if ed is None:
        return False
    if ed.sha256:
        return hashlib.sha256(raw).hexdigest() == ed.sha256
    return masked_sha256(raw) == CODE_MASKED_SHA256


def check_dump(path):
    """Prueft einen Dump. Rueckgabe: dict mit Kennwerten; sonst DumpError
    (code: not_found, not_3ds, cia, ncch, truncated, wrong_region, wrong_game,
    encrypted, code_mismatch)."""
    if not os.path.isfile(path):
        raise DumpError("not_found", "The file does not exist: %s" % path)
    size = os.path.getsize(path)
    with open(path, "rb") as f:
        head = f.read(0x200)
        if len(head) < 0x200:
            raise DumpError("not_3ds", "The file is too small to be a 3DS cartridge dump.")
        if head[0x100:0x104] != b"NCSD":
            if head[0x100:0x104] == b"NCCH":
                raise DumpError("ncch", "This is a single NCCH/CXI partition, not a full "
                                "cartridge dump. Please dump the whole cartridge as a "
                                "decrypted .3ds file (e.g. with GodMode9).")
            if _u32(head, 0) == 0x2020:
                raise DumpError("cia", "This is a CIA file (installable title), not a "
                                "cartridge dump. Please dump the cartridge as a decrypted "
                                ".3ds file (e.g. with GodMode9).")
            raise DumpError("not_3ds", "This is not a 3DS cartridge dump (.3ds). "
                            "No NCSD header found.")
        mu_ncsd = 0x200 << head[0x188 + 6]
        p0_off, p0_size = struct.unpack_from("<II", head, 0x120)
        p0_off *= mu_ncsd
        p0_size *= mu_ncsd
        if p0_size == 0 or p0_off < 0x200:
            raise DumpError("not_3ds", "The cartridge dump has no game partition.")
        if p0_off + 0x200 > size:
            raise DumpError("truncated", "The dump is incomplete (file ends before the "
                            "game partition).")
        f.seek(p0_off)
        ncch = f.read(0x200)
        if ncch[0x100:0x104] != b"NCCH":
            raise DumpError("not_3ds", "Partition 0 of the dump is not a valid NCCH "
                            "(bad or corrupted dump).")
        program_id = struct.unpack_from("<Q", ncch, 0x118)[0]
        product = ncch[0x150:0x160].split(b"\0")[0].decode("ascii", "replace")
        ed = EDITIONS.get(product)
        if ed is None or program_id != ed.program_id:
            if (ed is None and product.startswith(GAME_PREFIX)
                    and len(product) == len(DEFAULT_PRODUCT)):
                region = REGION_NAMES.get(product[-1], "other")
                raise DumpError("wrong_region", "This is the %s release of the game "
                                "(%s). Only the European releases are supported."
                                % (region, product))
            raise DumpError("wrong_game", "This is not Professor Layton and the Azran "
                            "Legacy (found product code '%s', title ID %016X; expected "
                            "for example %s, %016X)."
                            % (product, program_id, DEFAULT_PRODUCT,
                               EDITIONS[DEFAULT_PRODUCT].program_id))
        mu = 0x200 << ncch[0x188 + 6]
        flags7 = ncch[0x188 + 7]
        exefs_off = _u32(ncch, 0x1A0) * mu
        romfs_off, romfs_size = struct.unpack_from("<II", ncch, 0x1B0)
        romfs_off *= mu
        romfs_size *= mu
        if exefs_off == 0 or romfs_off == 0:
            raise DumpError("not_3ds", "The game partition has no ExeFS/RomFS "
                            "(bad or corrupted dump).")
        if p0_off + romfs_off + romfs_size > size:
            raise DumpError("truncated", "The dump is incomplete (file ends inside the "
                            "game data). Please dump the cartridge again.")
        f.seek(p0_off + exefs_off)
        exefs = f.read(0x200)
        f.seek(p0_off + romfs_off)
        romfs_magic = f.read(4)
        plain = exefs[0:8] == b".code\0\0\0" and romfs_magic == b"IVFC"
        if not plain:
            raise DumpError("encrypted", "The dump is encrypted. Please create a "
                            "decrypted dump (GodMode9: dump the cartridge, then use "
                            "'Decrypt file (...)' on the .3ds) and select that file.")
        code_off, code_size = struct.unpack_from("<II", exefs, 8)
        f.seek(p0_off + exefs_off + 0x200 + code_off)
        code = f.read(code_size)
        if not code_ok(code, product):
            raise DumpError("code_mismatch", "The game code in this dump does not match "
                            "the known %s release (bad, modified or patched dump?). "
                            "Please dump the cartridge again." % ed.language)
    return {"size": size, "program_id": program_id, "product": product,
            "language": ed.language, "tested": bool(ed.sha256),
            "nocrypto_flag": bool(flags7 & NOCRYPTO),
            "code_sha256": hashlib.sha256(code).hexdigest()}


# --- Bau -------------------------------------------------------------------

STEPS = [  # (Titel, Gewicht in % der Gesamtzeit, grob gemessen)
    ("Checking the dump", 2),
    ("Extracting the game data", 5),
    ("Recompiling and compiling (takes several minutes)", 91),
    ("Cleaning up", 2),
]


LAUNCHER = False         # Ausgabe im Format von RecompLauncher (Befehl prepare)


class Progress:
    def __init__(self):
        self.base = 0
        self.idx = 0

    def show(self, pct):
        if LAUNCHER:
            # Pruefen bleibt auf einer Zahl: erst zwei verschiedene gelten als Bau.
            emit("progress %.2f %s" % (max(1, min(99, pct)) / 100, STEPS[self.idx][0]))
        else:
            emit("@progress %d" % pct)

    def step(self, i):
        self.idx = i
        self.base = sum(w for _, w in STEPS[:i])
        if not LAUNCHER:
            emit("@step %d/%d %s" % (i + 1, len(STEPS), STEPS[i][0]))
        self.show(self.base)

    def part(self, frac):
        self.show(self.base + int(STEPS[self.idx][1] * max(0.0, min(1.0, frac))))


def emit(line):
    sys.stdout.write(line + "\n")
    sys.stdout.flush()


def fail(message, rc=2):
    emit(("" if LAUNCHER else "@error ") + message.replace("\n", " "))
    sys.exit(rc)


def fail_dump(e):
    """Falscher Dump: im Launcher zurueck zur Dateiauswahl, mit Grund."""
    if LAUNCHER:
        emit("wrong-input game " + e.message)
        sys.exit(2)
    fail(e.message)


def build_key(root=os.path.dirname(TOOLS)):
    """Pruefsumme ueber alles, woraus port.exe entsteht (ausser dem Dump)."""
    h = hashlib.sha256()
    for rel in BUILD_INPUTS:
        top = os.path.join(root, *rel.split("/"))
        files = [top] if os.path.isfile(top) else sorted(
            os.path.join(d, n) for d, _, names in os.walk(top) for n in names
            if "__pycache__" not in d)
        for path in files:
            with open(path, "rb") as f:
                data = f.read()
            h.update(("%s:%d:" % (os.path.relpath(path, root).replace("\\", "/"),
                                  len(data))).encode("utf-8"))
            h.update(data)
    try:
        import importlib.metadata as md
        h.update(("ziglang %s" % md.version("ziglang")).encode("ascii"))
    except ImportError:
        pass
    return h.hexdigest()


def read_mark(path):
    try:
        with open(path, encoding="ascii") as f:
            return f.read().strip()
    except (OSError, UnicodeDecodeError):
        return ""


def write_mark(path, text):
    with open(path, "w", encoding="ascii") as f:
        f.write(text + "\n")


def drop_mark(path):
    if os.path.exists(path):
        os.remove(path)


def dump_id(rom):
    st = os.stat(rom)
    return "%d-%d" % (st.st_size, st.st_mtime_ns)


def kept_product(game):
    """Ausgabe, deren Daten im Ordner liegen (game.json dort)."""
    try:
        with open(os.path.join(game, "game.json"), encoding="utf-8") as f:
            product = json.load(f)["product_code"]
    except (OSError, ValueError, KeyError, TypeError):
        return DEFAULT_PRODUCT
    return product if product in EDITIONS else DEFAULT_PRODUCT


def write_game_json(game, product):
    """game.json des Repos mit dem Produktcode dieser Ausgabe (prepare.py prueft ihn)."""
    with open(os.path.join(os.path.dirname(TOOLS), "game.json"), encoding="utf-8") as f:
        info = json.load(f)
    info["product_code"] = product
    with open(os.path.join(game, "game.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(info, f, indent=2)
        f.write("\n")


def kept_data(out, product):
    """Kennung des vollstaendig entpackten Dumps in <out>, sonst ''."""
    code = os.path.join(out, "exefs", "code.bin")
    need = [code, os.path.join(out, "segments.json"), os.path.join(out, "romfs_image.bin")]
    if not all(os.path.isfile(p) for p in need) or not os.path.isdir(os.path.join(out, "romfs")):
        return ""
    with open(code, "rb") as f:
        if not code_ok(f.read(), product):
            return ""
    return read_mark(os.path.join(out, "extracted.txt"))


def watch_objects(build, prog, stop):
    """Fortschritt beim Kompilieren: fertige Objektdateien zaehlen."""
    import corepath
    core = corepath.core_module("build")
    fixed = len(core.sources("windows" if WINDOWS else "linux")) + len(core.LUA_SOURCES) + 1     # + menu_theme.c
    last = -1
    while not stop.wait(2.0):
        try:
            total = fixed + sum(n.endswith(".c")
                                for n in os.listdir(os.path.join(build, "gen")))
            done = sum(n.endswith(".key") for n in os.listdir(os.path.join(build, OBJ)))
        except OSError:
            continue
        if done and done != last:
            last = done
            prog.part(GEN_SHARE + (0.98 - GEN_SHARE) * done / total)


def place_sdl(out):
    """Linux-Paket: SDL3 neben port legen (im Repo fehlt lib/, dann gilt die des Systems)."""
    src = os.path.join(os.path.dirname(os.path.dirname(TOOLS)), "lib", SDL)
    if WINDOWS or not os.path.isfile(src):
        return
    dst = os.path.join(out, SDL)
    shutil.copyfile(src, dst + ".new")
    os.replace(dst + ".new", dst)        # ein laufendes Spiel behaelt die alte Datei


def run_step(cmd, env=None, on_line=None):
    """Startet ein Python-Tool, reicht die Ausgabe zeilenweise durch."""
    full = [sys.executable, "-u"] + cmd
    emit("> " + " ".join(os.path.basename(c) if i < 2 else c for i, c in enumerate(full)))
    p = subprocess.Popen(full, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         env=env, cwd=os.path.dirname(TOOLS),
                         creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    for raw in p.stdout:
        line = raw.decode("utf-8", "replace").rstrip()
        emit("  " + line)
        if on_line:
            on_line(line)
    if p.wait() != 0:
        return False
    return True


def cmd_check(a):
    try:
        info = check_dump(a.rom)
    except DumpError as e:
        fail(e.message)
    emit("OK: %s (%s%s), title ID %016X, %.1f MiB, code SHA-256 %s"
         % (info["product"], info["language"], "" if info["tested"] else ", untested", info["program_id"], info["size"] / 2**20, info["code_sha256"]))
    return 0


def cmd_build(a):
    global LAUNCHER
    LAUNCHER = a.cmd == "prepare"
    t0 = time.time()
    prog = Progress()
    game = os.path.abspath(a.game)
    out = os.path.join(game, "out")
    build = os.path.join(game, "build")
    exe = os.path.join(out, PORT)
    built, extracted = os.path.join(game, "built.txt"), os.path.join(out, "extracted.txt")
    rom = os.path.abspath(a.rom) if a.rom else None

    prog.step(0)
    product = kept_product(game)
    if rom:
        try:
            info = check_dump(rom)
        except DumpError as e:
            fail_dump(e)
        emit("dump OK: %s, %s (%016X)" % (info["product"], info["language"], info["program_id"]))
        if not info["tested"]:
            emit("note: the %s release has not been tested yet; its code matches the "
                 "tested releases." % info["language"])
        if os.path.normcase(os.path.dirname(rom)).startswith(os.path.normcase(out)):
            fail("Please keep the dump outside the output folder.")
    key = build_key()
    reuse = False                        # entpackte Spieldaten weiterverwenden
    if LAUNCHER:
        kept = kept_data(out, product)
        reuse = bool(kept) and (rom is None or kept == dump_id(rom))
        if reuse and os.path.isfile(exe) and read_mark(built) == key:
            place_sdl(out)
            emit("progress 1 Already built")
            return 0
        if rom is None and not reuse:
            fail("The extracted game data is missing or incomplete. Choose your dump "
                 "(.3ds) again.")
    try:
        os.makedirs(out, exist_ok=True)
        os.makedirs(os.path.join(game, "mods"), exist_ok=True)
    except OSError as e:
        fail("Cannot create the output folder %s (%s). Choose a folder you can "
             "write to." % (out, e.strerror))
    free, want = shutil.disk_usage(game).free, MIN_FREE_REBUILD if reuse else MIN_FREE
    if free < want:
        fail("Not enough disk space in %s: %.1f GB free, about %.1f GB needed."
             % (game, free / 1e9, want / 1e9))
    if os.path.exists(exe):
        try:
            open(exe, "ab").close()       # schlaegt fehl, solange port.exe laeuft
        except OSError:
            fail("%s is still running. Close the game and try again." % PORT)
    drop_mark(built)
    if not reuse:
        drop_mark(extracted)
    if not a.keep_build:                  # Reste eines abgebrochenen Baus
        shutil.rmtree(build, ignore_errors=True)

    env = dict(os.environ, PYTHONIOENCODING="utf-8",
               ZIG_GLOBAL_CACHE_DIR=os.path.join(build, "zig-cache"),
               ZIG_LOCAL_CACHE_DIR=os.path.join(build, "zig-cache"))
    # game.json, menu.json und seeds.txt beschreiben das Spiel fuer den Core.
    if not reuse:
        product = info["product"]
        # sonst blieben beim Wechsel der Sprache Dateien der alten Ausgabe liegen
        shutil.rmtree(os.path.join(out, "romfs"), ignore_errors=True)
    if os.path.normcase(game) != os.path.normcase(os.path.dirname(TOOLS)):
        write_game_json(game, product)
        for name in ("seeds.txt", "menu.json"):
            shutil.copyfile(os.path.join(os.path.dirname(TOOLS), name), os.path.join(game, name))

    prog.step(2 if reuse else 1)
    t_build = time.time()
    stop = threading.Event()
    watcher = threading.Thread(target=watch_objects, args=(build, prog, stop), daemon=True)

    def build_line(line):
        if line.startswith("code_decomp.bin:"):      # entpackt, jetzt der Recompiler
            if not reuse:
                write_mark(extracted, dump_id(rom))
                prog.step(2)
            watcher.start()
    ok = run_step([os.path.join(TOOLS, "build.py"), "--game", game]
                  + ([] if reuse else ["--prepare", "--rom", rom]), env, build_line)
    stop.set()
    if watcher.is_alive():
        watcher.join()
    if not ok:
        fail("Building the game failed (see log).")
    if not os.path.isfile(exe):
        fail("Building the game failed: %s is missing." % exe)
    emit("build step: %.0f s" % (time.time() - t_build))

    prog.step(3)
    if not a.keep_build:
        shutil.rmtree(build, ignore_errors=True)
    place_sdl(out)
    write_mark(built, key)
    emit("finished in %.0f s" % (time.time() - t0))
    if LAUNCHER:
        emit("progress 1 Done")
    else:
        emit("@progress 100")
        emit("@done " + exe)
    return 0


def main(argv=None):
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check")
    c.add_argument("rom")
    b = sub.add_parser("build")
    b.add_argument("rom")
    b.add_argument("--game", required=True, help="Zielordner (enthaelt danach out/port.exe)")
    b.add_argument("--keep-build", action="store_true",
                   help="erzeugten Code und zig-Cache in <game>/build behalten")
    p = sub.add_parser("prepare")
    p.add_argument("--rom", help="Dump; darf fehlen, wenn die Spieldaten schon entpackt sind")
    p.add_argument("--game", required=True)
    p.set_defaults(keep_build=False)
    a = ap.parse_args(argv)
    return cmd_check(a) if a.cmd == "check" else cmd_build(a)


if __name__ == "__main__":
    sys.exit(main())
