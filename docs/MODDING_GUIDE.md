# Modding Guide

This guide is for people who want to **use or write mods** for the port.
The design notes and implementation details (German) are in
[`MODDING.md`](MODDING.md).

> **No game content in this repository.** Mods that replace text, graphics or
> sound necessarily contain material derived from the game. Build them from
> *your own* dump with `tools/modkit.py` and do not commit them to this
> repository. Share them only where you are allowed to.

## Quick start

1. Build the port as described in the [README](../README.md).
2. Create a folder `mods/` in the repository root (the folder you start
   `out\port.exe` from). Every subfolder of `mods/` is one mod.
3. Start the game with mods enabled:

   ```powershell
   .\out\port.exe --mods
   ```

   or enable them permanently in `out/port.ini`:

   ```ini
   [mods]
   enabled = 1
   # dir = mods
   ```

Mods are **off by default**. `--no-mods` overrides the ini, `--mods-dir
<folder>` loads mods from another folder. Mods are read once at start-up;
after adding, removing or changing a mod, restart the game. What was loaded
is printed to the console as `[mods] ...` lines.

## Layout of a mod

```
mods/
  my-mod/
    mod.ini                 # optional metadata and load priority
    romfs/<path>            # replaces (or adds) a whole RomFS file
    fa/<archive>/<entry>    # replaces one entry inside a .fa archive
    scripts/main.lua        # Lua script entry point
```

A mod may use any combination of these. `mod.ini`:

```ini
name = my-mod
version = 1
author = you
priority = 0
```

**Priority:** mods are applied in ascending `priority`, ties by folder name.
When two mods replace the same file or set the same input field, the one
applied later (higher priority) wins; conflicts are logged.

## Replacing files

The game keeps almost all of its content (scripts, text, graphics) in three
Level-5 `ARC0` archives: `lt6/arc/lt6_a.fa`, `lt6/arc/lt6_b.fa` and
`lt6/arc/lt6_uk.fa`. Music (`.bcstm`) and videos (`.moflex`) are plain RomFS
files.

* **Whole RomFS files:** put the replacement at the same path under
  `romfs/`, e.g. `mods/my-music/romfs/lt6/snd/uk/stream/BGM_002.dspadpcm.bcstm`.
  New files and folders are allowed. Path matching ignores case.
* **Single archive entries:** `fa/<RomFS path of the archive>/<entry path>`,
  e.g. `mods/my-text/fa/lt6/arc/lt6_uk.fa/txt/uk/01/01_010020.xs`.
  Only existing entries can be replaced; new entries are ignored (logged).
  Replacement entries may be stored uncompressed.

The original image is never modified; the port builds a virtual RomFS at
start-up and redirects reads.

### Modkit

`tools/modkit.py` lists and extracts content from your local RomFS image
(`out/romfs_image.bin`, created by the build from your dump):

```powershell
python tools/modkit.py romfs-list --find bcstm
python tools/modkit.py romfs-extract lt6/snd/uk/stream/BGM_002.dspadpcm.bcstm -o scratch/bgm.bcstm
python tools/modkit.py fa-list lt6/arc/lt6_uk.fa --find txt/uk/01
python tools/modkit.py fa-extract lt6/arc/lt6_uk.fa txt/uk/01/01_010020.xs -o scratch/dialog.xs --xscr
python tools/modkit.py make-testmod     # example text mod -> mods/testmod-dialog/
```

`--xscr` additionally unpacks the three sections of a script/text block
(`.xs`); section 2 holds the text. `make-testmod` replaces the first line of
the first dialog in Froenborg with `** MODKIT TEST **` and is a good template
for text mods.

**Current limits:** replacement text must have the same length as the
original (longer text needs the XSCR offset table, which is not decoded
yet); archive entries can be replaced, not added.

## Lua scripts

A mod with `scripts/main.lua` runs Lua 5.4. The main chunk runs once at
start-up; register callbacks there:

```lua
on_load(function()
  log("hello from " .. mod.name)
end)

on_frame(function(frame)
  if host.key("F6") then
    local m = host.mouse()
    if m.inside_touch then
      input.set{ touch = true, touch_x = m.x, touch_y = m.y }
    end
  end
end)
```

`on_frame` runs once per guest VBlank (60 times per second of game time)
while all game threads are paused, so reading and writing game memory there
is safe.

### API

| Function | Description |
|---|---|
| `on_load(fn)` | `fn()` once after all mods' main chunks (call only from the main chunk) |
| `on_frame(fn)` | `fn(frame)` once per guest VBlank; `frame` = game frame counter |
| `mod.name`, `mod.priority` | folder name, priority from `mod.ini` |
| `mem.read_u8/u16/u32/s8/s16/s32/f32(addr)` | read game memory (little-endian) |
| `mem.write_u8/u16/u32/f32(addr, v)` | write game memory |
| `input.get()` | `{a, b, x, y, l, r, start, select, up, down, left, right, circle_x, circle_y, touch, touch_x, touch_y}` as the game will see it this frame |
| `input.set{...}` | override any of these fields until the next VBlank (only inside `on_frame`); buttons `true/false`, `circle_*` -156..156, `touch_x` 0..319, `touch_y` 0..239 (clamped) |
| `host.mouse()` | `{x, y, inside_touch, down, over_window, top_x, top_y, inside_top}`: mouse in touch-screen pixels (and `top_x/top_y` in top-screen pixels), also without a click; works with one window and with `--split-screens` |
| `host.key(name)` | is a host key held? Names as in `port.ini` (`"F6"`, `"A"`, `"SPACE"`, `"0x41"`); read-only, the key still works normally |
| `host.set_cursor(mode)` | `"arrow"`, `"hidden"` or `"crosshair"` over the game windows |
| `guest.frame()`, `guest.vblank()`, `guest.time_ns()` | game frame, VBlank counter, game time since start in ns |
| `log(...)`, `print(...)` | write `[mod:<name>] ...` to the console/log |
| `require("name")` | load `scripts/name.lua` of the same mod (`a.b` = `scripts/a/b.lua`) |

Invalid addresses, unknown input fields or key names raise a Lua error.

### Function hooks

Every translated game function can run Lua code before, after or instead of
its body. `addr` is the address of the function's first instruction (the
`fn_XXXXXXXX` name in the generated C code, `build/gen_boot.c`):

```lua
-- change the first argument
hook.before(0x00123450, function(regs)
  regs.r0 = 1
end)

-- look at (and change) the result; entry = registers when the body started
hook.after(0x00123450, function(regs, entry)
  log(string.format("f(%d) = %d", entry.r0, regs.r0))
end)

-- skip the body; return value(s) go to r0 (and r1)
hook.replace(0x00123450, function(regs)
  return 42
end)
```

| Item | Description |
|---|---|
| `hook.before(addr, fn)` | `fn(regs)` before the body; change arguments in `regs.r0..r3` |
| `hook.after(addr, fn)` | `fn(regs, entry)` after the body; `regs.r0`/`r1` hold the result and may be changed; `entry` = registers at body entry (after all before hooks), read-only |
| `hook.replace(addr, fn)` | `fn(regs)` instead of the body. Returns `r0[, r1]`: integer (masked to 32 bits), `true`/`false` (1/0) or `nil` (register unchanged). The function then returns to its caller like `bx lr` |
| `regs.r0` ... `regs.r15`, `regs.sp`, `regs.lr`, `regs.pc` | read (0..0xFFFFFFFF) and write (integer) the game thread's registers; `pc` (= `r15`) is the function address and read-only. Valid only while the hook runs |
| `hook.*(addr, fn, when)` | optional condition: `when = {r0 = .., ..., r12 = .., sp = .., lr = ..}`. The hook only runs when the registers at entry have exactly these values (for `after`: the registers the body saw). The port checks this in C without calling Lua; on a mismatch the function runs as if it had no hook. Conditions are checked at entry, before any before hook changes registers, so a before hook cannot make a condition match. A hook registered inside a hook runs from the next call on |

* An address that is not the start of a translated function raises a Lua
  error that names the nearest function start before it.
* Hooks run on the game thread that calls the function, while all other game
  threads wait, so `mem.*` is safe inside a hook. `input.set` is only
  allowed in `on_frame`.
* Several mods may hook the same function: before/after hooks run in mod
  order (ascending priority); for `hook.replace` the higher priority wins
  and the conflict is logged.
* Same sandbox, instruction budget (per hook call) and error handling as
  other callbacks: an error disables the mod and removes all its hooks; the
  original body runs again.
* Hooks cost nothing measurable while no hook is registered. Every call
  that reaches Lua costs time, so a hook on a function that the game calls
  thousands of times per frame slows the game down noticeably. If you only
  care about one caller or one argument, pass a `when` condition (e.g.
  `{lr = <return address>, r1 = <key>}`): calls that do not match never
  reach Lua.
* `hook.before`/`hook.after` do not change the game's timing in
  `--deterministic` runs; `hook.replace` skips the body's work and
  therefore shifts the virtual time slightly.

### Sandbox and limits

* Available: base, `string`, `table`, `math`, `utf8`, `coroutine`.
  Not available: `io`, `os`, `debug`, `package`, `dofile`, `loadfile`,
  `string.dump`; `load` accepts text only. Mods cannot read files, start
  programs or load DLLs.
* `math.random` has a fixed seed; the only clock is `guest.time_ns()`.
  Avoid relying on `pairs` order over table keys or `tostring(table)` if
  your mod must be reproducible.
* Each call (main chunk, `on_load`, every `on_frame`, every hook call) may run at most
  50 million Lua instructions; the VM may use at most 256 MiB.
* An error (syntax, runtime, budget) is logged with file, line and stack
  traceback; that mod is then disabled, the game and other mods continue.
* With `--deterministic` (test runs) `host.*` is neutral: no mouse, no keys.

### Examples

`mods-examples/` contains three Lua mods (our own code, no game content).
Copy one into `mods/` to try it:

* `frame-log` only reads and logs (memory, input, time; uses `require`).
* `input-demo`: hold **F6** to touch the touch screen at the mouse position
  without clicking; the pointer becomes a crosshair over the touch screen.
  It also taps "New Game" once at game frame 2550.
* `magnifier-mouse` (uses function hooks): in investigation mode the
  magnifying glass on the top screen follows the mouse (no click needed),
  a left click on the top screen investigates, and the Windows pointer is
  hidden over the top screen while the mode is active; `Esc` leaves the
  mode by tapping "Back to Map" for you. Outside the mode a left click on
  the top screen taps the middle of the touch screen (to advance dialogs
  without moving to the lower screen; in a puzzle this taps the middle of
  the board, so click the lower screen there); otherwise
  nothing changes. It only *reads* the magnifier position and moves it by
  generating stylus slides, exactly like a player would.

```powershell
Copy-Item -Recurse mods-examples\input-demo mods\input-demo
.\out\port.exe --mods
```

To try the magnifier mod: copy it, start with `--mods`, continue a save
game and tap the magnifying-glass icon (top right of the touch screen) to
enter investigation mode, then move the mouse over the top screen:

```powershell
Copy-Item -Recurse mods-examples\magnifier-mouse mods\magnifier-mouse
.\out\port.exe --mods
```

## Not available yet

* **Drawing** (`draw.text`, `draw.rect` overlays).
* Longer replacement text, adding archive entries.
* Texture replacement (e.g. a sharper, high-resolution font).
