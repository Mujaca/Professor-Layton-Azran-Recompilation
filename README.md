# Professor Layton and the Azran Legacy – PC Port (Static Recompilation)

A native Windows and Linux PC port of *Professor Layton and the Azran Legacy* (Nintendo
3DS, European release), built by **static recompilation** – not an emulator.
Play it in up to 10x resolution, with 60 or 120 FPS motion smoothing, mouse,
keyboard or gamepad, and mods.

**[Download the latest version](https://github.com/Mujaca/Professor-Layton-Azran-Recompilation/releases/latest)**
· [How to install](#installing-and-playing)
· [Modding guide](docs/MODDING_GUIDE.md)
· [FAQ](#faq)

**This repository contains no game code or assets.** You need your own legally
dumped copy of the game; the build turns *your* dump into the executable on
your machine.

## Features

* Native program for Windows (Direct3D 11 or Vulkan, selectable in the options
  menu, same picture) and Linux (Vulkan, new and experimental)
* Internal resolution up to 10x, anti-aliasing and texture filters for sharp
  text and 2D graphics
* Optional in-between frames for 60 or 120 FPS; the game logic keeps its
  original speed
* Both screens in one window, side by side, in two windows, or the touch
  screen as a small overlay
* Options menu inside the game (`Esc` or `F1`), configurable keys, XInput
  gamepads, touch screen by mouse
* Mods: replacement files and sandboxed Lua scripts

## How it works

The game's ARM11 code is translated ahead of time into C (`core/tools/recomp`),
and a custom runtime (`core/runtime/`) provides the 3DS kernel, system services,
the PICA200 GPU (software rasterizer and a hardware renderer for Direct3D 11 or Vulkan), DSP audio and
input. Both live in the shared
[3DS Recomp Core](https://github.com/Mujaca/3DS-Recomp-Core), which can be used
for other 3DS games too. The
[Azahar](https://github.com/azahar-emu/azahar) emulator served only as a
reference for reading and comparing behaviour; none of its code is linked.

## Disclaimer
This project was made almost entirely with AI (mainly DeepSeek V4.1-Flash and
Claude Opus 5.5). It is a personal experiment to explore what AI is capable of.
If you dislike the use of AI, please don't use this project.

Yes, I am a software engineer, and no, I have almost no experience in this
field. Part of me simply wanted to try it. I do think AI is a powerful and
interesting tool, and I find the technology fascinating. At the same time, what
it is capable of scares me: many questions remain unanswered, and there are
things that worry me. But exploring those questions wasn't the goal of this
project.

I am well aware of both the benefits and the downsides of AI. If you just want
to harass me for using it, I will block you.

## Status

The game boots, plays its intro films, shows the title screen and menus, and
lets you start a new game or continue a save. Story scenes, puzzles and the
action scenes we tested run with sound and saving at the game's own 30 frames
per second, also at a higher internal resolution. It has not been verified in a
full playthrough yet: this is a work-in-progress research project, so expect
bugs and occasional hangs. Progress and milestones are tracked in
[`docs/ROADMAP.md`](docs/ROADMAP.md).

## Installing and playing

The release package (`LaytonAzran-<version>-Windows-x64.zip`) is the easiest
way to build and play the port: it bundles everything needed (an embedded
Python, the Zig C compiler, the recompiler and runtime sources and their
license texts) and installs or downloads nothing. It contains no game content.

1. You need Windows 10/11 (x64) with a Direct3D 11 GPU, about 3 GB of free
   disk space and a **decrypted** dump of a European cartridge
   (see [supported versions](#supported-versions); `.3ds`, e.g. made with
   GodMode9 on your own console).
2. Download `LaytonAzran-<version>-Windows-x64.zip` from the
   [Releases](https://github.com/Mujaca/Professor-Layton-Azran-Recompilation/releases)
   page, extract it to a folder you can write to and start
   `LaytonAzran.exe` (up to v0.4.0 it was called `LaytonBuilder.exe`).
3. Click **Choose dump...** (or drop the `.3ds` onto the window or onto
   `LaytonAzran.exe`). The builder checks the dump first - it must be a
   full cartridge dump of the European release, decrypted and unmodified -
   and explains what is wrong otherwise (wrong region, encrypted dump, CIA
   file, other game, incomplete or modified dump).
4. The build runs with a progress display; the first build takes several
   minutes. The result goes to the `game` folder next to the builder.
5. Click **Play**, or use the shortcut `game\Play Professor Layton`
   (or start `game\out\port.exe`).

Your dump is only read, never copied or changed. Save games
(`game\out\savedata`), `game\out\port.ini` and the logs
(`game\out\logs`) are kept when you build again. Command line:
`LaytonAzran.exe <dump.3ds> [--out <folder>] [--headless]`; the build log
is written to `<folder>\builder.log`. `LaytonAzran.exe --play` starts the
built game directly.

The package also contains a `recomplauncher.json`, so that
[RecompLauncher](https://recomplauncher.com) can set up the game from your
dump, change its settings and start it.

Maintainers build the package with `python tools/make_builder.py` from the
repository and a local cache of the bundled downloads (exact files, versions
and checksums: `python tools/make_builder.py --print-artefacts`,
[`docs/TOOLS.md`](docs/TOOLS.md); `--fetch` downloads missing files, which
are always checked against the pinned SHA-256). Pushing a tag `v*` runs the
GitHub workflow `.github/workflows/release-builder.yml`, which builds the
packages for Windows and Linux the same way and attaches them to a new release.

### Linux

The Linux version is new: so far it has only been tested in WSL, not on a real
Linux graphics card or a Steam Deck. Please
[report](https://github.com/Mujaca/Professor-Layton-Azran-Recompilation/issues)
how it runs for you.

1. You need 64-bit Linux with glibc 2.35 or newer (Ubuntu 22.04, Debian 12,
   SteamOS 3 ...), a graphics driver with Vulkan 1.3, about 3 GB of free disk
   space and the same kind of dump as on Windows.
2. Download `LaytonAzran-<version>-Linux-x64.tar.gz` from the
   [Releases](https://github.com/Mujaca/Professor-Layton-Azran-Recompilation/releases)
   page and extract it.
3. Run `./LaytonAzran /path/to/your-dump.3ds` in that folder. It builds the
   game (a few minutes) and starts it. Next time `./LaytonAzran` is enough.

Everything is included (Python, compiler, SDL 3). The `game` folder has the
same layout as on Windows; the program is `game/out/port`.

## Supported versions

The language of the game is the language of your cartridge.

| Language | Product code | Title ID | Status |
| --- | --- | --- | --- |
| English | `CTR-P-AL6P` | `00040000000F3000` | tested |
| German | `CTR-P-AL6D` | `00040000000F3100` | works, not played through yet |
| French | `CTR-P-AL6F` | `00040000000F3200` | untested |
| Spanish | `CTR-P-AL6S` | `00040000000F3300` | untested |
| Italian | `CTR-P-AL6I` | `00040000000F3400` | untested |
| Dutch | `CTR-P-AL6H` | `00040000000F3500` | untested |

The English and German programs are identical except for one byte, the number
of the language. The builder accepts an untested version only if its program
matches in the same way. If you have one of these cartridges, please report
whether it works.

## Requirements (building from source)

* Windows 10/11 (x64), a GPU with Direct3D 11 (`python core/tools/build.py
  --game . --target linux` builds the Linux program from there, see
  [`core/docs/LINUX.md`](https://github.com/Mujaca/3DS-Recomp-Core/blob/main/docs/LINUX.md))
* Python 3.10+
* A **decrypted** dump of a European cartridge
  ([supported versions](#supported-versions); `.3ds`, e.g. made with GodMode9 on your own console)

## Building from source

1. Get the shared core (recompiler and runtime), a git submodule:

   ```powershell
   git submodule update --init core
   ```

2. Place your dump in the repository root under exactly this name:
   `Professor Layton and the Azran Legacy (Europe).3ds`
3. Install the Python dependencies (the C compiler comes with `ziglang`):

   ```powershell
   pip install pyctr capstone keystone-engine unicorn ziglang numpy pillow
   ```

4. Extract the game data and build:

   ```powershell
   python tools/build.py            # extract the dump, recompile + compile -> out/port.exe
   ```

   The first run takes a few minutes; later runs only compile what changed.

5. Run:

   ```powershell
   .\out\port.exe
   ```

   (Double-clicking `out\port.exe` works too: it finds its data in the
   parent folder.)

   The Direct3D 11 renderer is the default (`--renderer vulkan` uses Vulkan). `Esc` or `F1` opens the
   options menu inside the game. `--scale 2` (up to `10`) renders at a
   higher internal resolution; with it, `--texture-filter` (`linear`,
   `xbrz`, `sharp` or `net`) smooths text and 2D graphics that would
   otherwise show up as blocky pixels, `--antialias 1` smooths the edges of
   3D graphics and `--smooth 60` (or `120`) shows in-between frames. All of
   this is display only and also in `[display]` in `out/port.ini`. `--split-screens` opens
   one window per screen, F11 toggles fullscreen. `--renderer soft` selects
   the software rasterizer (slower, but the reference implementation).

## Controls

The top screen and the touch screen are shown in one window; click the lower
screen to touch. Default keys (configurable in `out/port.ini`, created on first
start): A = `X`, B = `Z`, X = `S`, Y = `A`, L = `Q`, R = `W`, Start = `Enter`,
Select = `Backspace`, D-Pad = arrow keys, Circle Pad = `I`/`J`/`K`/`L`.
An XInput gamepad works as well. Save games are stored in `out/savedata`.

`port.exe` starts without a console window. Its output is always written to
`out/logs/port-<date>-<time>-<pid>.log` (the last 10 logs are kept) – attach
the newest log when reporting a bug. `--console` (or `[debug] console = 1` in
`out/port.ini`) shows the output live; `--fps` shows the game's frame rate.

## Mods

The port can load mods: replacement files (text, graphics, music, videos)
and sandboxed Lua scripts (memory access, input, mouse, function hooks).
Mods are off by default; start with `--mods`. See the
[Modding Guide](docs/MODDING_GUIDE.md); `mods-examples/` has an example
mod that lets the magnifier in investigation mode follow the mouse.

## FAQ

**Is this an emulator?** No. The game's code is translated to C once and
compiled to a normal Windows program. No 3DS emulator is needed or included.

**Where do I get the game?** From your own cartridge. The project does not
provide or link to ROMs. The dump must be a decrypted `.3ds` file.

**Which version of the game works?** The European cartridges, see
[supported versions](#supported-versions). The US, Japanese and other versions
are not supported.

**Can I play in German, French, Spanish, Italian or Dutch?** Yes, with the
cartridge of that language: in Europe every language was sold as its own
cartridge, and each contains only that language, so there is no language
setting. English and German are tested, the others are not.

**Does it run on Linux, macOS or the Steam Deck?** There is an
experimental [Linux version](#linux), tested in WSL only; the Steam Deck is
untested. A macOS version (Apple Silicon) can be compiled, but has never run on
a real Mac, so there is no download for it.

**Can I use my save files?** The port keeps its own saves in `out/savedata`.
Importing saves from a console or an emulator is not tested.

**Does it work for other 3DS games?** Not this repository. Its recompiler
and runtime are game-independent, but every new game needs work: see the
[3DS Recomp Core](https://github.com/Mujaca/3DS-Recomp-Core).

## Repository layout

```
core/              shared core (git submodule 3DS-Recomp-Core):
                   recompiler, runtime, Lua and their self-tests
game.json          product code, title and console name for the core
seeds.txt          function addresses the scanner does not find
tools/workarounds/ game-specific deviations (debt list, currently empty)
recomplauncher.json setup, settings and start for RecompLauncher
tools/starter/     LaytonAzran.exe (release package starter, Win32 C)
tools/g3ds/        analysis tools (trace diff, guest refs, ...)
mods-examples/     example mods (Lua, no game content)
tests/             texture decoder test (IMGC)
docs/              roadmap, reference notes, tool docs (mostly German)
```

`python tools/check.py` runs all self-tests, the build and the frontier
check (boot progress compared against a reference trace).

Most project documentation in `docs/` is written in German.
[`AGENTS.md`](AGENTS.md) describes the rules for the (AI-assisted) development
process.

## Legal

This project is not affiliated with or endorsed by Nintendo or Level-5.
*Professor Layton* is a trademark of Level-5 Inc. No ROM, game code, assets or
keys are distributed here; you must own the game and dump it yourself.

The source code is licensed under the
[GNU General Public License v3.0](LICENSE).
