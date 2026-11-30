-- Lupe folgt der Maus (Beispiel-Mod, docs/MODDING.md Stufe C).
--
-- Im Untersuchungsmodus ("Investigation Mode") steht die Lupe auf dem
-- oberen Bildschirm; das Spiel bewegt sie wie ein Touchpad: Wischen auf dem
-- Touchscreen verschiebt sie relativ, ein kurzes Antippen untersucht die
-- Stelle unter der Lupe. Dieser Mod
--   * fuehrt die Lupe zur Mausposition ueber dem oberen Bildschirm (ohne
--     Klick), indem er Wischbewegungen auf dem Touchscreen erzeugt
--     (input.set, geschlossener Regelkreis auf die Lupenposition),
--   * macht aus einem Linksklick ueber dem oberen Bildschirm ein kurzes
--     Antippen (untersuchen),
--   * blendet den Windows-Zeiger nur waehrend des Modus ueber dem oberen
--     Bildschirm aus,
--   * tippt bei ESC "Back to Map" unten auf dem Touchscreen an
--     (Touchscreen-Punkt 160,220; Raum verlassen),
--   * macht ausserhalb des Modus aus einem Linksklick ueber dem oberen
--     Bildschirm ein Antippen der Touchscreen-Mitte (Dialoge weiter).
-- Ausserhalb des Modus setzt der Mod nur bei einem Klick oben eine Eingabe
-- und laesst den Zeiger in Ruhe. Er schreibt keinen Gastspeicher; er liest nur die Lupenposition.
--
-- Spieladressen (nur hier, EUR-Fassung; Befund in docs/MODDING.md,
-- "Beispiel-Mod Lupe"):
--   0x0027E7F8  Knoten einer Szene nach Schluessel suchen
--               (r0 = Szene, r1 = Schluessel -> r0 = Knoten oder 0).
--   0x001773A8  Ruecksprungadresse in der Skript-Native 0x00177370: das
--               Untersuchungsskript ruft sie in jedem Spielframe des Modus
--               mit dem Lupen-Knoten auf (sonst nirgends mit diesem
--               Schluessel) -> Erkennung "Modus aktiv" und Knotenzeiger.
--   0x81FBB1B2  Schluessel (Namens-Hash aus den Spieldaten) des Lupen-Knotens.
--   +0x364/+0x368  Position des Knotens (f32, Pixel des oberen Bildschirms):
--               Positionskomponente bei +0x34C, darin +0x18/+0x1C (geschrieben
--               von 0x0026D498, aufgerufen von 0x0027E7E8 "Position setzen").

local FN_FIND_NODE     = 0x0027E7F8
local LR_CURSOR_NATIVE = 0x001773A8
local KEY_CURSOR       = 0x81FBB1B2
local OFF_X, OFF_Y     = 0x364, 0x368

-- Regelkreis (gemessen: 1 Touch-Pixel Wischen bewegt die Lupe um ~1,2
-- Pixel waagrecht und ~2 Pixel senkrecht; die Lupe bleibt in etwa
-- x 21..379, y 50..219, am Rand schwenkt das Spiel die Kamera).
local GAIN_X, GAIN_Y = 0.25, 0.15   -- Touch-Pixel je Pixel Abweichung
local MAX_STEP = 8                  -- Touch-Pixel je Spielframe
local DEAD = 3                      -- Pixel: Ziel erreicht
local START = 6                     -- Pixel: erst ab dieser Abweichung wischen
local MIN_HOLD = 12                 -- Spielframes: kuerzer losgelassen waere ein "Antippen"
local IDLE_RELEASE = 8              -- Spielframes am Ziel, dann loslassen
local PAD_X0, PAD_X1, PAD_Y0, PAD_Y1 = 24, 296, 24, 216   -- Wischbereich
local TAP_VBLANKS = 6               -- Antippen: 3 Spielframes
local LIFT_VBLANKS = 4              -- Pause ohne Beruehrung vor neuem Druck

-- Mauseingabe: host.mouse(), fuer deterministische Tests ein Skriptpfad
-- (scripts/testpath.lua, siehe test/testpath.lua; im Normalbetrieb fehlt er).
local mouse = host.mouse
local testpath = false
do
  local ok, tp = pcall(require, "testpath")
  if ok and type(tp) == "table" and type(tp.mouse) == "function" then
    mouse = tp.mouse
    testpath = true
    log("Testpfad aktiv (scripts/testpath.lua)")
  end
end

-- Modus-Erkennung: Knotenzeiger aus der Suche der Native, je Spielframe neu.
-- Die Knotensuche laeuft sehr oft; die Bedingung (Ruecksprung + Schluessel)
-- prueft der Port in C, Lua laeuft nur fuer den einen Aufruf je Spielframe.
local node, seen = nil, -1000
hook.after(FN_FIND_NODE, function(r, entry)
  if r.r0 ~= 0 then
    node = r.r0
    seen = guest.frame()
  end
end, { lr = LR_CURSOR_NATIVE, r1 = KEY_CURSOR })

local cursor_mode = "arrow"
local function set_cursor(mode)
  if mode ~= cursor_mode then
    host.set_cursor(mode)
    cursor_mode = mode
  end
end

local function clamp(v, lo, hi)
  if v < lo then return lo elseif v > hi then return hi end
  return v
end

-- Zustand: "idle" (keine Beruehrung), "drag" (gedrueckt, wischt), "tap"
-- (Antippen laeuft). lift = VBlanks ohne Beruehrung vor dem naechsten Druck.
local state, lift = "idle", 0
local tx, ty = 160, 120
local hold, at_target, tap_left = 0, 0, 0
local last_frame = -1
local was_down, pending_tap = false, false
local esc_was, pending_exit = false, false
local out_tap = 0                   -- VBlanks Antippen ausserhalb des Modus
local tap_x, tap_y = 160, 120
local EXIT_X, EXIT_Y = 160, 220     -- "Back to Map" auf dem Touchscreen
local active_before = false

local function release()
  if state ~= "idle" then
    state = "idle"
    lift = LIFT_VBLANKS
  end
end

on_frame(function(frame)
  local active = node ~= nil and frame - seen <= 2
  if not active then
    if active_before then
      log(string.format("Lupenmodus aus (Spielframe %d)", frame))
      set_cursor("arrow")
      state, lift, pending_tap, pending_exit = "idle", 0, false, false
    end
    active_before = false
    -- Ausserhalb des Modus: Linksklick auf den oberen Bildschirm = kurzes
    -- Antippen der Touchscreen-Mitte (z. B. Dialog nach dem Untersuchen
    -- weiter, ohne nach unten zu wechseln).
    local m = mouse(frame)
    local down = m.down and m.inside_top
    esc_was = host.key("ESC")   -- gehaltenes ESC loest beim Moduseintritt nichts aus
    if down and not was_down and out_tap == 0 then out_tap = TAP_VBLANKS end
    was_down = down
    if out_tap > 0 then
      input.set{ touch = true, touch_x = 160, touch_y = 120 }
      out_tap = out_tap - 1
    end
    return
  end
  if not active_before then
    log(string.format("Lupenmodus an (Spielframe %d)", frame))
    active_before = true
    out_tap = 0
  end

  local m = mouse(frame)
  set_cursor(m.inside_top and "hidden" or "arrow")
  local down = m.down and m.inside_top
  if down and not was_down then pending_tap = true end
  was_down = down
  local esc = host.key("ESC")
  if esc and not esc_was then pending_exit = true end
  esc_was = esc

  -- ESC: "Back to Map" unten auf dem Touchscreen antippen (Raum verlassen).
  if pending_exit and state == "drag" and hold >= MIN_HOLD then release() end
  if pending_exit and state == "idle" and lift == 0 then
    pending_exit, pending_tap = false, false
    state, tap_left, tap_x, tap_y = "tap", TAP_VBLANKS, EXIT_X, EXIT_Y
  end

  local new_frame = frame ~= last_frame
  last_frame = frame
  if lift > 0 then lift = lift - 1 end

  -- Klick: laufendes Wischen beenden, dann kurz antippen.
  if pending_tap and state == "drag" and hold >= MIN_HOLD then release() end
  if pending_tap and state == "idle" and lift == 0 then
    pending_tap = false
    state, tap_left, tap_x, tap_y = "tap", TAP_VBLANKS, 160, 120
  end
  if state == "tap" then
    input.set{ touch = true, touch_x = tap_x, touch_y = tap_y }
    tap_left = tap_left - 1
    if tap_left == 0 then release() end
    return
  end

  local cx, cy = mem.read_f32(node + OFF_X), mem.read_f32(node + OFF_Y)
  if testpath and new_frame and frame % 2 == 0 then
    log(string.format("Lupe F%d %.0f %.0f Maus %s %s Zustand %s", frame, cx, cy,
        tostring(m.inside_top and m.top_x), tostring(m.inside_top and m.top_y), state))
  end
  local gx = clamp(m.inside_top and m.top_x or cx, 21, 379)
  local gy = clamp(m.inside_top and m.top_y or cy, 50, 219)
  local ex, ey = gx - cx, gy - cy
  local far = math.abs(ex) > START or math.abs(ey) > START

  if state == "idle" then
    if far and lift == 0 and not pending_tap then
      state, tx, ty, hold, at_target = "drag", 160, 120, 0, 0
    else
      return
    end
  elseif new_frame then
    hold = hold + 1
    if math.abs(ex) <= DEAD and math.abs(ey) <= DEAD then
      at_target = at_target + 1
    else
      at_target = 0
      tx = tx + clamp(ex * GAIN_X, -MAX_STEP, MAX_STEP)
      ty = ty + clamp(ey * GAIN_Y, -MAX_STEP, MAX_STEP)
    end
    if hold >= MIN_HOLD and (at_target >= IDLE_RELEASE or
        tx < PAD_X0 or tx > PAD_X1 or ty < PAD_Y0 or ty > PAD_Y1) then
      release()       -- am Ziel oder Rand des Wischbereichs: neu ansetzen
      return
    end
    tx, ty = clamp(tx, PAD_X0, PAD_X1), clamp(ty, PAD_Y0, PAD_Y1)
  end
  input.set{ touch = true, touch_x = math.floor(tx + 0.5), touch_y = math.floor(ty + 0.5) }
end)
