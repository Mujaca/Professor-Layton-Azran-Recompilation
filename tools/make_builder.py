"""Baut das Builder-Paket fuer Endnutzer (Arbeitspaket 6) als ZIP.

  python tools/make_builder.py                         # Artefakte aus scratch/builder-cache/
  python tools/make_builder.py --cache D --out O       # anderer Cache-/Zielordner
  python tools/make_builder.py --print-artefacts       # Liste der noetigen Downloads
  python tools/make_builder.py --target linux --sdl libSDL3.so.0    # Linux-Paket (tar.gz)
  python tools/make_builder.py --standin               # NUR LOKALER TEST, siehe unten

Das Skript laedt nichts herunter. Die Artefakte in ARTEFACTS (eingebettetes
Python von python.org, Wheels von PyPI) muessen vorher im Cache-Ordner
liegen; ihre SHA-256 werden geprueft (Eintrag sha256 = None: noch nicht
festgelegt -> Abbruch, ausser --allow-unpinned, das die gemessenen Werte
zum Eintragen ausgibt).

Paketinhalt (ZIP-Wurzel LaytonAzran-<version>-Windows-x64/):
  LaytonAzran.exe          Starter (tools/starter/starter.c, mit dem
                           gebuendelten zig gebaut)
  recomplauncher.json      Einrichtung und Einstellungen fuer RecompLauncher
  README.txt               Anleitung fuer Nutzer (englisch)
  LICENSES/                Lizenztexte aller gebuendelten Teile + THIRD_PARTY.txt
  BUILDINFO.txt            Commit, Artefakte mit SHA-256
  python/                  eingebettetes Python, Lib/site-packages mit
                           pyctr, pycryptodomex, capstone, ziglang;
                           pythonXY._pth: Suchpfad inkl. src\\tools, src\\core\\tools
  src/                     LICENSE, game.json, menu.json, seeds.txt, tools/ (nur Baupfad),
                           core/ (Submodul: Recompiler, Runtime, Lua)

Das Linux-Paket (LaytonAzran-<version>-Linux-x64.tar.gz) hat denselben Aufbau:
LaytonAzran (tools/starter/starter.sh) statt der exe, python/ von
python-build-standalone, dazu lib/libSDL3.so.0.

Reproduzierbar: feste Reihenfolge, Zeitstempel = Commitzeit von HEAD,
deflate Stufe 9; der Starter wird mit festen Flags gebaut (zig/lld schreibt
keinen Zeitstempel). Gleicher Commit + gleiche Artefakte = gleiches ZIP.

--standin (nur fuer Tests ohne Downloads): statt der Artefakte wird eine
lokale CPython-Installation (--standin-python, Standard: die laufende) in
das Layout der Embeddable-Distribution umgebaut und die installierten
Pakete aus deren site-packages (per RECORD) kopiert. Das Ergebnis heisst
*-STANDIN.zip und ist nicht zur Veroeffentlichung bestimmt.
"""
import argparse
import gzip
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NAME = "LaytonAzran"

# --- Artefakte (Downloads, vom Menschen freizugeben) --------------------------
# Wheels sind versionsunabhaengig (py3-none / cp37-abi3), passen also zu jeder
# Python-3-Version der Embeddable-Distribution.
ARTEFACTS = [
    {"kind": "python", "name": "python-3.10.11-embed-amd64.zip", "version": "3.10.11",
     "url": "https://www.python.org/ftp/python/3.10.11/python-3.10.11-embed-amd64.zip",
     "sha256": "608619f8619075629c9c69f361352a0da6ed7e62f83a0e19c63e0ea32eb7629d", "license": "PSF-2.0 (LICENSE.txt im Archiv)"},
    {"kind": "wheel", "name": "pyctr-0.7.6-py3-none-any.whl", "project": "pyctr",
     "version": "0.7.6",
     "url": "https://files.pythonhosted.org/packages/py3/p/pyctr/pyctr-0.7.6-py3-none-any.whl",
     "sha256": "60fe1dfa2af9fc518a2e4b38e39f42e48eae1f27c594e677836fd04726bb2323", "license": "MIT"},
    {"kind": "wheel", "name": "pycryptodomex-3.24.2-cp37-abi3-win_amd64.whl",
     "project": "pycryptodomex", "version": "3.24.2",
     "url": "https://files.pythonhosted.org/packages/cp37/p/pycryptodomex/"
            "pycryptodomex-3.24.2-cp37-abi3-win_amd64.whl",
     "sha256": "6e912e3a21061bf8f4ce89223cb46f5e98a6b32420d08d770605891a2be266c6", "license": "BSD-2-Clause / Public Domain"},
    {"kind": "wheel", "name": "capstone-5.0.9-py3-none-win_amd64.whl", "project": "capstone",
     "version": "5.0.9",
     "url": "https://files.pythonhosted.org/packages/py3/c/capstone/"
            "capstone-5.0.9-py3-none-win_amd64.whl",
     "sha256": "732cedbbb56d42e723f14d7af6387f1454194a820b4b96b56d1e53f865ef85d0", "license": "BSD-3-Clause"},
    {"kind": "wheel", "name": "ziglang-0.17.1-py3-none-win_amd64.whl", "project": "ziglang",
     "version": "0.17.1",
     "url": "https://files.pythonhosted.org/packages/py3/z/ziglang/"
            "ziglang-0.17.1-py3-none-win_amd64.whl",
     "sha256": "69c3dfc3aff6a297ec4017aa904782c0e450eb988982d7f675d83edce27526fb", "license": "MIT (+ Lizenzen der mitgelieferten libc/libc++)"},
]

# Linux-Paket (--target linux): dieselben Versionen, dazu SDL3 als Bibliothek.
# SDL3 wird aus dem Quellpaket gebaut (.github/workflows, tools/starter/build_sdl.sh).
ARTEFACTS_LINUX = [
    {"kind": "python", "name": "cpython-3.12.16+20261215-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz",
     "version": "3.12.16",
     "url": "https://github.com/astral-sh/python-build-standalone/releases/download/20261215/"
            "cpython-3.12.16%2B20261215-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz",
     "sha256": "482ab7e324d42b0701f9ae88a8a86e9591b84a9a89d69e91d760796474609aad",
     "license": "PSF-2.0 (python-build-standalone)"},
    next(a for a in ARTEFACTS if a.get("project") == "pyctr"),
    {"kind": "wheel", "name": "pycryptodomex-3.24.2-cp37-abi3-manylinux2014_x86_64.manylinux_2_17_x86_64.whl",
     "project": "pycryptodomex", "version": "3.24.2",
     "url": "https://files.pythonhosted.org/packages/05/18/38963ed164a09e2de52f2f8308937254bb7c1ec42ef6a9873d793c62f1bd/"
            "pycryptodomex-3.24.2-cp37-abi3-manylinux2014_x86_64.manylinux_2_17_x86_64.whl",
     "sha256": "e340408a601003f235b50117cd16f87b2a5b4760765aafe93340eeaadeb0414d",
     "license": "BSD-2-Clause / Public Domain"},
    {"kind": "wheel", "name": "capstone-5.0.9-py3-none-manylinux_2_17_x86_64.manylinux2014_x86_64.whl",
     "project": "capstone", "version": "5.0.9",
     "url": "https://files.pythonhosted.org/packages/d1/39/17747862222bb062e86b501f1f148d5ff589b77908b080d30f7f085cbfb7/"
            "capstone-5.0.9-py3-none-manylinux_2_17_x86_64.manylinux2014_x86_64.whl",
     "sha256": "273fd8d747d2e35c88f91450be51a603ecfaafb00d96d9f315dcb8689c86193e",
     "license": "BSD-3-Clause"},
    {"kind": "wheel", "name": "ziglang-0.17.1-py3-none-manylinux_2_12_x86_64.manylinux2010_x86_64.musllinux_1_1_x86_64.whl",
     "project": "ziglang", "version": "0.17.1",
     "url": "https://files.pythonhosted.org/packages/59/e3/2a34676370a11c36b7cd04ffb2439c1089c0530cf4b01408c77cf7f8d9c3/"
            "ziglang-0.17.1-py3-none-manylinux_2_12_x86_64.manylinux2010_x86_64.musllinux_1_1_x86_64.whl",
     "sha256": "ea6cc5d87b033cf0aedfbc8f9549a908cae6c50ac31f1698188fa48a74524b54",
     "license": "MIT"},
]
# Teile des Linux-Pythons, die der Bau nicht braucht.
LINUX_SKIP = ("python/include/", "python/share/", "python/lib/pkgconfig/", "python/lib/tcl", "python/lib/tk",
              "python/lib/itcl", "python/lib/thread", "python/lib/libtcl", "python/lib/libtk",
              "python/lib/python3.12/site-packages/", "python/lib/python3.12/idlelib/",
              "python/lib/python3.12/tkinter/", "python/lib/python3.12/turtledemo/",
              "python/lib/python3.12/ensurepip/", "python/lib/python3.12/lib2to3/", "python/lib/python3.12/test/")
SDL_LIB = "libSDL3.so.0"

# Quellen im Paket (git ls-files unter diesen Pfaden), je Git-Repo. Nur der
# Baupfad: builder.py, build.py, Workaround-Tabelle und der Core (Submodul).
SRC_PATHS = [
    "LICENSE", "game.json", "menu.json", "seeds.txt",
    "tools/builder.py", "tools/build.py", "tools/corepath.py", "tools/workarounds/",
]
CORE_PATHS = [
    "LICENSE", "README.md", "tools/build.py", "tools/prepare.py", "tools/recomp/",
    "tools/icon.py", "tools/menu_theme.py", "tools/upscale/apply.py",
    "runtime/", "third_party/",
]
REPOS = [("", SRC_PATHS), ("core/", CORE_PATHS)]      # (Praefix im Paket, Pfade)
# Schutz gegen Spielinhalte im Paket (siehe .gitignore).
FORBIDDEN_EXT = {".3ds", ".cia", ".cci", ".cxi", ".cfa", ".bin", ".fa", ".bcstm",
                 ".bcsar", ".moflex", ".bmp", ".png", ".wav"}

STARTER_FLAGS = ["-target", "x86_64-windows-gnu", "-Os", "-s", "-std=c11", "-municode",
                 "-Wall", "-Wextra", "-Wno-unused-parameter"]
STARTER_LIBS = ["-lcomctl32", "-lcomdlg32", "-lshell32", "-lole32", "-luser32", "-lgdi32",
                "-Wl,--subsystem,windows"]

# Teile der Standardbibliothek, die die Embeddable-Distribution nicht enthaelt
# (nur fuer --standin).
STANDIN_LIB_SKIP = {"site-packages", "test", "idlelib", "tkinter", "turtledemo",
                    "ensurepip", "lib2to3", "venv", "__pycache__", "distutils", "pydoc_data"}
STANDIN_DLL_SKIP_PREFIX = ("_test", "_tkinter", "tcl", "tk", "py.ico", "pyc.ico", "pyd.ico")


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def git(*args, cwd=ROOT):
    return subprocess.run(["git"] + list(args), cwd=cwd, capture_output=True, text=True,
                          check=True).stdout.strip()


def print_artefacts(artefacts):
    print("Benoetigte Artefakte (in den Cache-Ordner legen):")
    for a in artefacts:
        print("  %-48s %s\n      %s\n      sha256: %s" % (
            a["name"], a["license"], a["url"], a["sha256"] or "(noch festzulegen)"))
    if artefacts is not ARTEFACTS:
        return
    print("Alternative fuer die Wheels:\n  pip download --no-deps --only-binary=:all: "
          "--platform win_amd64 --python-version 3.10 -d <cache> "
          + " ".join("%s==%s" % (a["project"], a["version"])
                     for a in ARTEFACTS if a["kind"] == "wheel"))


# --- Staging -----------------------------------------------------------------

class Stage:
    """Sammelt Dateien (Paketpfad -> Bytes oder Quelldatei)."""

    def __init__(self, site="python/Lib/site-packages/"):
        self.files = {}
        self.exe = set()          # ausfuehrbar (nur im tar von Bedeutung)
        self.links = {}           # Paketpfad -> Ziel
        self.site = site          # Ordner der Python-Pakete

    def add_bytes(self, rel, data, exe=False):
        self.files[rel.replace("\\", "/")] = ("b", data)
        if exe:
            self.exe.add(rel)

    def add_file(self, rel, src):
        self.files[rel.replace("\\", "/")] = ("f", src)

    def read(self, rel):
        kind, v = self.files[rel]
        if kind == "b":
            return v
        with open(v, "rb") as f:
            return f.read()


def stage_python_embed(st, zip_path):
    pth = None
    with zipfile.ZipFile(zip_path) as z:
        for info in sorted(z.infolist(), key=lambda i: i.filename):
            if info.is_dir():
                continue
            data = z.read(info)
            if info.filename.endswith("._pth"):
                pth = info.filename
            st.add_bytes("python/" + info.filename, data)
    if pth is None:
        raise SystemExit("FEHLER: keine ._pth-Datei in %s" % zip_path)
    return pth[:-len("._pth")]           # z. B. python310


def stage_python_linux(st, tar_path):
    """python-build-standalone (install_only_stripped): python/bin, python/lib."""
    with tarfile.open(tar_path) as t:
        for m in t:
            if m.name.startswith(LINUX_SKIP) or (m.name.startswith("python/bin/") and
                                                 not m.name.startswith("python/bin/python3.12")):
                continue
            if m.issym():
                st.links[m.name] = m.linkname
            elif m.isfile():
                st.add_bytes(m.name, t.extractfile(m).read(), exe=bool(m.mode & 0o100))
    if "python/bin/python3.12" not in st.files:
        raise SystemExit("FEHLER: python3.12 fehlt in %s" % tar_path)
    # Suchpfad wie python310._pth unter Windows, relativ zu site-packages
    up = "../" * 4
    st.add_bytes(st.site + "layton.pth", ("%ssrc/tools\n%ssrc/core/tools\n" % (up, up)).encode())


def stage_python_standin(st, pydir):
    ver = "python%d%d" % sys.version_info[:2]
    if os.path.normcase(os.path.abspath(pydir)) != os.path.normcase(sys.base_prefix):
        raise SystemExit("FEHLER: --standin-python muss die laufende Installation sein "
                         "(%s)" % sys.base_prefix)
    for fn in ["python.exe", "pythonw.exe", "python3.dll", ver + ".dll", "vcruntime140.dll",
               "vcruntime140_1.dll", "LICENSE.txt"]:
        p = os.path.join(pydir, fn)
        if os.path.exists(p):
            st.add_file("python/" + fn, p)
    dlls = os.path.join(pydir, "DLLs")
    for fn in sorted(os.listdir(dlls)):
        if fn.endswith((".pyd", ".dll")) and not fn.startswith(STANDIN_DLL_SKIP_PREFIX):
            st.add_file("python/" + fn, os.path.join(dlls, fn))
    buf = io.BytesIO()
    lib = os.path.join(pydir, "Lib")
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
        for dp, dn, fns in os.walk(lib):
            dn[:] = sorted(d for d in dn if d not in STANDIN_LIB_SKIP)
            for fn in sorted(fns):
                if fn.endswith(".py"):
                    full = os.path.join(dp, fn)
                    rel = os.path.relpath(full, lib).replace("\\", "/")
                    zi = zipfile.ZipInfo(rel, (1980, 1, 1, 0, 0, 0))
                    zi.compress_type = zipfile.ZIP_DEFLATED
                    with open(full, "rb") as f:
                        z.writestr(zi, f.read())
    st.add_bytes("python/%s.zip" % ver, buf.getvalue())
    return ver


def stage_wheel(st, whl):
    with zipfile.ZipFile(whl) as z:
        for info in sorted(z.infolist(), key=lambda i: i.filename):
            if info.is_dir():
                continue
            name = info.filename
            parts = name.split("/")
            if parts[0].endswith(".data"):
                if len(parts) > 2 and parts[1] in ("purelib", "platlib"):
                    name = "/".join(parts[2:])
                else:
                    continue                # scripts/headers/data: nicht noetig
            st.add_bytes(st.site + name, z.read(info), exe=bool(info.external_attr >> 16 & 0o100))


def stage_installed(st, sp, project, version):
    """--standin: installiertes Paket per RECORD kopieren (wie aus dem Wheel)."""
    di = os.path.join(sp, "%s-%s.dist-info" % (project, version))
    if not os.path.isdir(di):
        raise SystemExit("FEHLER: %s %s nicht installiert (%s)" % (project, version, di))
    n = 0
    with open(os.path.join(di, "RECORD"), encoding="utf-8") as f:
        for line in f:
            rel = line.rsplit(",", 2)[0]
            if (not rel or rel.startswith("..") or "__pycache__" in rel or rel.endswith(".pyc")
                    or rel.endswith(("/INSTALLER", "/REQUESTED", "/direct_url.json"))):
                continue
            src = os.path.join(sp, rel)
            if os.path.isfile(src):
                st.add_file("python/Lib/site-packages/" + rel, src)
                n += 1
    return n


def head_blobs(repo, paths, files):
    """Inhalt aus HEAD (wie im Repo gespeichert, LF) fuer unveraenderte
    Dateien - unabhaengig von core.autocrlf des Arbeitsbaums."""
    changed = set(git("diff", "--name-only", "HEAD", "--", cwd=repo).splitlines())
    known = set(git("ls-tree", "-r", "--name-only", "HEAD", "--", *paths, cwd=repo).splitlines())
    tracked = [f for f in files if f in known and f not in changed]
    if not tracked:
        return {}
    req = "".join("HEAD:%s\n" % f for f in tracked).encode("utf-8")
    out = subprocess.run(["git", "cat-file", "--batch"], cwd=repo, input=req,
                         capture_output=True, check=True).stdout
    blobs, pos = {}, 0
    for f in tracked:
        nl = out.index(b"\n", pos)
        size = int(out[pos:nl].split()[2])
        blobs[f] = out[nl + 1:nl + 1 + size]
        pos = nl + 1 + size + 1
    return blobs


def stage_sources(st):
    # versionierte + neue, nicht ignorierte Dateien (Test vor dem Commit);
    # unveraenderte aus HEAD, geaenderte/neue aus dem Arbeitsbaum
    count = 0
    for prefix, paths in REPOS:
        repo = os.path.join(ROOT, prefix)
        files = git("ls-files", "--cached", "--others", "--exclude-standard", "--",
                    *paths, cwd=repo).splitlines()
        files = [f for f in files if os.path.isfile(os.path.join(repo, f))]
        blobs = head_blobs(repo, paths, files)
        for rel in sorted(files):
            if os.path.splitext(rel)[1].lower() in FORBIDDEN_EXT:
                raise SystemExit("FEHLER: %s%s darf nicht ins Paket (Spielinhalt?)" % (prefix, rel))
            if rel in blobs:
                data = blobs[rel]
            else:
                with open(os.path.join(repo, rel), "rb") as f:
                    data = f.read()
            if len(data) > 4 << 20:
                raise SystemExit("FEHLER: %s%s ist unerwartet gross" % (prefix, rel))
            st.add_bytes("src/" + prefix + rel, data)
        count += len(files)
    return count


def write_pth(st, ver):
    # Eingebettetes Python ignoriert PYTHONPATH; der Suchpfad steht hier.
    # ..\src\core\tools: recomp-Paket fuer "python -m recomp.cli" (core/tools/build.py).
    st.add_bytes("python/%s._pth" % ver,
                 ("%s.zip\r\n.\r\nLib\\site-packages\r\n..\\src\\tools\r\n"
                  "..\\src\\core\\tools\r\n" % ver).encode())


def stage_licenses(st, wheels, ver_info, linux=False):
    lic = {}
    lic["LICENSES/LaytonPort-GPL-3.0.txt"] = st.read("src/LICENSE")
    for p in ("python/LICENSE.txt", "python/lib/python3.12/LICENSE.txt"):
        if p in st.files:
            lic["LICENSES/Python/LICENSE.txt"] = st.read(p)
    for name, d in (("Lua", "lua"), ("Vulkan-Headers", "vulkan"), ("SDL3", "SDL3")):
        lic["LICENSES/%s/LICENSE" % name] = st.read("src/core/third_party/%s/LICENSE" % d)
    for project, version in wheels:
        prefix = "%s%s-%s.dist-info/" % (st.site, project, version)
        for rel in sorted(st.files):
            if not rel.startswith(prefix):
                continue
            tail = rel[len(prefix):]
            base = tail.split("/")[-1].upper()
            if tail.startswith("licenses/") or base.startswith(("LICENSE", "COPYING", "AUTHORS",
                                                                   "COPYRIGHT", "NOTICE")):
                lic["LICENSES/%s/%s" % (project, tail)] = st.read(rel)
    # zig: LICENSE liegt auch im Paketordner (gleicher Text wie dist-info)
    zl = st.site + "ziglang/LICENSE"
    if zl in st.files:
        lic["LICENSES/ziglang/LICENSE"] = st.read(zl)
    for k, v in lic.items():
        st.add_bytes(k, v)
    txt = THIRD_PARTY % ver_info
    if linux:
        for a, b in THIRD_PARTY_LINUX:
            if a not in txt:
                raise SystemExit("FEHLER: THIRD_PARTY_LINUX passt nicht: %r" % a)
            txt = txt.replace(a, b)
        txt = txt.replace("\\", "/")
    st.add_bytes("LICENSES/THIRD_PARTY.txt", (txt if linux else txt.replace("\n", "\r\n")).encode())


THIRD_PARTY = """Third-party components in this package
=======================================

This package contains the source code of the Layton port (GPL-3.0, see
LaytonPort-GPL-3.0.txt) and the following third-party software. Each
component keeps its own license; the full texts are in this folder.

* Python %(python)s (embeddable distribution) - folder python\\
  Python Software Foundation License; see Python\\LICENSE.txt, which also
  lists the licenses of the libraries included in the Windows build
  (OpenSSL, libffi, bzip2, xz, zlib, SQLite, the Microsoft C runtime ...).
  Source: https://www.python.org/

* pyctr %(pyctr)s - MIT License; see pyctr\\. https://github.com/ihaveamac/pyctr
* pycryptodomex %(pycryptodomex)s - BSD-2-Clause / Public Domain; see
  pycryptodomex\\. https://www.pycryptodome.org
* capstone %(capstone)s (Python binding + capstone.dll) - BSD-3-Clause; see
  capstone\\. https://www.capstone-engine.org
* ziglang %(ziglang)s (Zig compiler, used as C compiler) - MIT License; see
  ziglang\\LICENSE. Zig ships libc/libc++ sources and headers with their own
  licenses (mingw-w64, musl, glibc, wasi-libc, LLVM libc++/libc++abi/
  libunwind ...), see ziglang\\licenses\\. https://ziglang.org
  LaytonAzran.exe itself is compiled with this Zig and links parts of the
  mingw-w64 runtime (see ziglang\\licenses\\ziglang\\lib\\libc\\mingw\\COPYING).
* Lua 5.4.7 (compiled into port.exe) - MIT License; see Lua\\LICENSE.
  https://www.lua.org
* Vulkan headers 1.4.370 (used to compile port.exe) - Apache-2.0 OR MIT, used
  under MIT; see Vulkan-Headers\\LICENSE. https://github.com/KhronosGroup/Vulkan-Headers
* SDL 3.2.10 headers (source only, not used by the Windows build) - zlib License;
  see SDL3\\LICENSE. https://www.libsdl.org

No game content (code, graphics, sound, text) and no keys are included.
The game is built on your computer from your own dump.
"""

THIRD_PARTY_LINUX = [
    ("(embeddable distribution) - folder", "(python-build-standalone) - folder"),
    ("  lists the licenses of the libraries included in the Windows build\n"
     "  (OpenSSL, libffi, bzip2, xz, zlib, SQLite, the Microsoft C runtime ...).\n"
     "  Source: https://www.python.org/\n",
     "  lists the licenses of included libraries (OpenSSL, libffi, bzip2, xz, zlib,\n"
     "  SQLite ...). Source: https://github.com/astral-sh/python-build-standalone\n"),
    ("capstone.dll", "libcapstone.so"),
    ("  LaytonAzran.exe itself is compiled with this Zig and links parts of the\n"
     "  mingw-w64 runtime (see ziglang\\licenses\\ziglang\\lib\\libc\\mingw\\COPYING).\n", ""),
    ("compiled into port.exe", "compiled into the game"),
    ("used to compile port.exe", "used to compile the game"),
    ("* SDL 3.2.10 headers (source only, not used by the Windows build) - zlib License;\n  see",
     "* SDL 3 (headers 3.2.10, library lib/libSDL3.so.0 built from the unmodified 3.4.22\n"
     "  release) - zlib License; see"),
]

README_LINUX = """Professor Layton and the Azran Legacy - native Linux port
=====================================================

This package builds the native Linux port of "Professor Layton and the
Azran Legacy" from YOUR OWN dump of the game. It contains no game content.
Everything needed to build is included (Python, the Zig C compiler, the
recompiler and runtime sources, SDL 3); nothing is installed and nothing is
downloaded.

The Linux version is new and has been tested in WSL only, not yet on a real
Linux graphics card. Please report problems:
https://github.com/Mujaca/Professor-Layton-Azran-Recompilation/issues

What you need
-------------
* 64-bit Linux (x86-64) with glibc 2.35 or newer (Ubuntu 22.04, Debian 12,
  Fedora 36, SteamOS 3 ...)
* a graphics card and driver with Vulkan 1.3
* about 3 GB of free disk space
* a DECRYPTED dump of a European cartridge (English or German; French, Spanish,
  Italian and Dutch are untested), as a .3ds file, e.g. made with GodMode9
  on your own console ("Dump cart", then "Decrypt file" on the .3ds).

How to build and play
---------------------
1. Extract the archive to a folder you can write to.
2. In a terminal in that folder:   ./LaytonAzran /path/to/your-dump.3ds
   Started without a dump, it asks for one.
3. The first build takes several minutes, then the game starts. Next time,
   ./LaytonAzran starts the game right away.

Your dump is only read; it is never copied or changed. The "game" folder
contains the derived files (the program, extracted game data); do not share
it. Save games are kept in game/out/savedata, settings in game/out/port.ini,
logs in game/out/logs. Building again keeps them.

Command line: ./LaytonAzran <dump.3ds> [--out <folder>] [--headless]
(--headless only builds; the log is in <folder>/builder.log.)
./LaytonAzran --play [--out <folder>] starts the built game directly.

RecompLauncher (https://recomplauncher.com) can set up and start this
package by itself; recomplauncher.json tells it how.

Licenses
--------
The port is free software under the GNU GPL v3.0; its source code is in
src/. Third-party components and their licenses: LICENSES/THIRD_PARTY.txt.
This project is not affiliated with or endorsed by Nintendo or Level-5.
"""

README = """Professor Layton and the Azran Legacy - native PC port
===================================================

This package builds the native Windows port of "Professor Layton and the
Azran Legacy" from YOUR OWN dump of the game. It contains no game content.
Everything needed to build is included (Python, the Zig C compiler, the
recompiler and runtime sources); nothing is installed and nothing is
downloaded.

What you need
-------------
* Windows 10/11 (64-bit) with a Direct3D 11 graphics card
* about 3 GB of free disk space
* a DECRYPTED dump of a European cartridge (English or German; French, Spanish,
  Italian and Dutch are untested), as a .3ds file, e.g. made with GodMode9
  on your own console
  ("Dump cart", then "Decrypt file" on the .3ds).

How to build
------------
1. Extract this ZIP to a folder you can write to (not "Program Files").
2. Start LaytonAzran.exe and click "Choose dump..." (or drop the .3ds
   onto the window or onto LaytonAzran.exe).
3. The builder checks the dump (European release, decrypted, intact) and
   then builds the game. The first build takes several minutes.
4. Click "Play" (next time, start LaytonAzran.exe again), or use "Play Professor Layton" in the "game" folder
   (or start game\\out\\port.exe directly).

Your dump is only read; it is never copied or changed. The "game" folder
contains the derived files (port.exe, extracted game data); do not share
it. Save games are kept in game\\out\\savedata, settings in
game\\out\\port.ini, logs in game\\out\\logs. Building again keeps them.

Command line: LaytonAzran.exe <dump.3ds> [--out <folder>] [--headless]
(--headless builds without a window; the log is in <folder>\\builder.log.)
LaytonAzran.exe --play [--out <folder>] starts the built game directly.

RecompLauncher (https://recomplauncher.com) can set up and start this
package by itself; recomplauncher.json tells it how.

Licenses
--------
The port is free software under the GNU GPL v3.0; its source code is in
src\\. Third-party components and their licenses: LICENSES\\THIRD_PARTY.txt.
This project is not affiliated with or endorsed by Nintendo or Level-5.
"""


def build_starter(st, workdir):
    """Starter mit dem gebuendelten zig bauen (aus dem Staging entpackt)."""
    zdir = os.path.join(workdir, "zig")
    prefix = "python/Lib/site-packages/ziglang/"
    n = 0
    for rel, (kind, v) in st.files.items():
        if rel.startswith(prefix):
            dst = os.path.join(zdir, rel[len(prefix):].replace("/", os.sep))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            if kind == "f":
                shutil.copyfile(v, dst)
            else:
                with open(dst, "wb") as f:
                    f.write(v)
            n += 1
    if n == 0:
        raise SystemExit("FEHLER: ziglang fehlt im Staging")
    src = os.path.join(ROOT, "tools", "starter")
    out = os.path.join(workdir, NAME + ".exe")
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=os.path.join(workdir, "zc"),
               ZIG_LOCAL_CACHE_DIR=os.path.join(workdir, "zc"))
    p = subprocess.run([os.path.join(zdir, "zig.exe"), "cc"] + STARTER_FLAGS +
                       ["starter.c", "starter.rc", "-o", out] + STARTER_LIBS,
                       cwd=src, env=env, capture_output=True, text=True)
    if p.returncode != 0 or not os.path.exists(out):
        sys.stdout.write(p.stdout + p.stderr)
        raise SystemExit("FEHLER: Starter nicht gebaut")
    with open(out, "rb") as f:
        st.add_bytes(NAME + ".exe", f.read())


def write_zip(st, path, top, epoch):
    t = time.gmtime(max(epoch, 315532800))
    stamp = (t.tm_year, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec - t.tm_sec % 2)
    tmp = path + ".tmp"
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for rel in sorted(st.files):
            zi = zipfile.ZipInfo(top + "/" + rel, stamp)
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            zi.create_system = 0
            z.writestr(zi, st.read(rel), compresslevel=9)
    os.replace(tmp, path)


def write_tar(st, path, top, epoch):
    """tar.gz: anders als zip behaelt es Ausfuehrungsrechte und Links."""
    tmp = path + ".tmp"
    with open(tmp, "wb") as raw, \
            gzip.GzipFile("", "wb", compresslevel=9, fileobj=raw, mtime=epoch) as gz, \
            tarfile.open(fileobj=gz, mode="w", format=tarfile.PAX_FORMAT) as t:
        for rel in sorted(set(st.files) | set(st.links)):
            ti = tarfile.TarInfo(top + "/" + rel)
            ti.mtime = epoch
            if rel in st.links:
                ti.type, ti.linkname, ti.mode = tarfile.SYMTYPE, st.links[rel], 0o777
                t.addfile(ti)
                continue
            data = st.read(rel)
            ti.size, ti.mode = len(data), 0o755 if rel in st.exe else 0o644
            t.addfile(ti, io.BytesIO(data))
    os.replace(tmp, path)


def add_starter_sh(st):
    rel = "tools/starter/starter.sh"
    data = head_blobs(ROOT, [rel], [rel]).get(rel)
    if data is None:
        with open(os.path.join(ROOT, rel), "rb") as f:
            data = f.read()
    st.add_bytes(NAME, data.replace(b"\r\n", b"\n"), exe=True)


def fetch_artefacts(cache, artefacts):
    """Nur auf ausdruecklichen Wunsch (--fetch): fehlende Artefakte laden.
    Die Pruefung gegen die festgelegten SHA-256 bleibt beim Paketbau; eine
    veraenderte Datei bricht dort ab."""
    import urllib.request
    os.makedirs(cache, exist_ok=True)
    for art in artefacts:
        p = os.path.join(cache, art["name"])
        if os.path.isfile(p):
            continue
        print("lade %s" % art["url"])
        tmp = p + ".part"
        with urllib.request.urlopen(art["url"], timeout=300) as r, open(tmp, "wb") as f:
            shutil.copyfileobj(r, f, 1 << 20)
        os.replace(tmp, p)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--cache", default=os.path.join(ROOT, "scratch", "builder-cache"))
    ap.add_argument("--out", default=os.path.join(ROOT, "scratch", "builder-dist"))
    ap.add_argument("--print-artefacts", action="store_true")
    ap.add_argument("--allow-unpinned", action="store_true",
                    help="Artefakte ohne festgelegten SHA-256 zulassen (Hashes werden ausgegeben)")
    ap.add_argument("--standin", action="store_true",
                    help="lokale Python-Installation statt Artefakten (nur Test)")
    ap.add_argument("--standin-python", default=sys.base_prefix)
    ap.add_argument("--fetch", action="store_true",
                    help="fehlende Artefakte von ihrer URL in --cache laden (danach wie "
                         "immer per SHA-256 geprueft; fuer CI und einen leeren Cache)")
    ap.add_argument("--target", choices=["windows", "linux"], default="windows")
    ap.add_argument("--sdl", help="libSDL3.so.0 fuer --target linux")
    a = ap.parse_args()
    linux = a.target == "linux"
    if linux and (a.standin or not a.sdl or not os.path.isfile(a.sdl)):
        ap.error("--target linux braucht --sdl <libSDL3.so.0> und geht nicht mit --standin")
    artefacts = ARTEFACTS_LINUX if linux else ARTEFACTS
    if a.print_artefacts:
        print_artefacts(artefacts)
        return 0
    if a.fetch:
        fetch_artefacts(a.cache, artefacts)

    t0 = time.time()
    st = Stage("python/lib/python3.12/site-packages/") if linux else Stage()
    core = os.path.join(ROOT, "core")
    if not os.path.isfile(os.path.join(core, "tools", "build.py")):
        raise SystemExit("FEHLER: Submodul core fehlt: git submodule update --init core")
    commit = git("rev-parse", "HEAD")
    dirty = bool(git("status", "--porcelain", "--", *SRC_PATHS,
                     "tools/starter/", "tools/make_builder.py", "recomplauncher.json", "core"))
    epoch = int(git("log", "-1", "--format=%ct"))
    version = git("rev-parse", "--short=10", "HEAD") + ("-dirty" if dirty else "")
    if dirty:
        print("WARNUNG: Arbeitsbaum hat Aenderungen im Paketinhalt - nicht reproduzierbar")
    versions = {"python": "?"}
    used = []
    wheels = [(x["project"], x["version"]) for x in artefacts if x["kind"] == "wheel"]

    if a.standin:
        print("STAND-IN: Python aus %s, Pakete aus dessen site-packages" % a.standin_python)
        ver = stage_python_standin(st, a.standin_python)
        versions["python"] = "%d.%d.%d (stand-in)" % sys.version_info[:3]
        sp = os.path.join(a.standin_python, "Lib", "site-packages")
        for project, version_ in wheels:
            n = stage_installed(st, sp, project, version_)
            used.append(("%s %s (installiert, stand-in)" % (project, version_), "-", n))
    else:
        missing, bad = [], []
        for art in artefacts:
            p = os.path.join(a.cache, art["name"])
            if not os.path.isfile(p):
                missing.append(art["name"])
                continue
            h = sha256_file(p)
            if art["sha256"] is None:
                print("UNGEPINNT %s sha256=%s" % (art["name"], h))
                if not a.allow_unpinned:
                    bad.append(art["name"] + " (sha256 nicht festgelegt)")
            elif h != art["sha256"]:
                bad.append("%s (sha256 %s, erwartet %s)" % (art["name"], h, art["sha256"]))
        if missing or bad:
            for m in missing:
                print("FEHLT:", m)
            for b in bad:
                print("FALSCH:", b)
            print()
            print_artefacts(artefacts)
            return 1
        for art in artefacts:
            p = os.path.join(a.cache, art["name"])
            if art["kind"] == "python":
                if linux:
                    stage_python_linux(st, p)
                else:
                    ver = stage_python_embed(st, p)
                versions["python"] = art["version"]
            else:
                stage_wheel(st, p)
            used.append((art["name"], sha256_file(p), 0))
    for project, version_ in wheels:
        versions[project] = version_
    if not linux:
        write_pth(st, ver)
    nsrc = stage_sources(st)
    st.add_bytes("README.txt", (README_LINUX if linux else README.replace("\n", "\r\n")).encode())
    # Aus HEAD wie die Quellen, sonst haengt das ZIP an core.autocrlf.
    rl = "recomplauncher.json"
    blob = head_blobs(ROOT, [rl], [rl]).get(rl)
    if blob is None:
        with open(os.path.join(ROOT, rl), "rb") as f:
            blob = f.read()
    st.add_bytes(rl, blob)
    stage_licenses(st, wheels, versions, linux)
    if linux:
        add_starter_sh(st)
        with open(a.sdl, "rb") as f:
            st.add_bytes("lib/" + SDL_LIB, f.read(), exe=True)
        used.append((SDL_LIB, sha256_file(a.sdl), 0))
    else:
        with tempfile.TemporaryDirectory(prefix="mkbuilder-") as wd:
            build_starter(st, wd)
    info = ["LaytonAzran package", "commit: %s%s" % (commit, " (dirty)" if dirty else ""),
            "core commit: %s" % git("rev-parse", "HEAD", cwd=core),
            "stand-in (NOT FOR RELEASE): %s" % ("yes" if a.standin else "no"),
            "python: %s" % versions["python"], "artefacts:"]
    for name, h, _ in used:
        info.append("  %s  %s" % (h, name))
    st.add_bytes("BUILDINFO.txt", ("\r\n".join(info) + "\r\n").encode())

    os.makedirs(a.out, exist_ok=True)
    top = "%s-%s-%s-x64" % (NAME, version, "Linux" if linux else "Windows")
    zname = top + ("-STANDIN" if a.standin else "") + (".tar.gz" if linux else ".zip")
    zpath = os.path.join(a.out, zname)
    (write_tar if linux else write_zip)(st, zpath, top, epoch)
    size = os.path.getsize(zpath)
    print("Quellen: %d Dateien, Paket: %d Dateien" % (nsrc, len(st.files)))
    print("geschrieben: %s (%.1f MiB, sha256 %s) in %.0f s" % (
        zpath, size / 2**20, sha256_file(zpath), time.time() - t0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
