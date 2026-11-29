-- Skriptpfad fuer den deterministischen Test (docs/MODDING.md, "Beispiel-Mod
-- Lupe"): ersetzt host.mouse(), wenn diese Datei nach scripts/testpath.lua
-- kopiert wird. Spielframes ab Szene `lupe` (tools/scene.py, Lupenmodus ab
-- ~7218). Je Eintrag: ab Spielframe, Maus im oberen Bildschirm (x, y; nil =
-- Maus nicht ueber dem oberen Bildschirm), Taste gedrueckt.
local PATH = {
  {7200, 300, 180, false},   -- Maus wartet rechts unten, Lupe faehrt hin
  {7300, 190, 100, false},   -- auf eine Untersuchungsstelle (Lupe wird orange)
  {7380, 190, 100, true},    -- Linksklick: Antippen = untersuchen
  {7382, 190, 100, false},
  {7440, 80, 200, false},    -- folgt weiter
  {7500, nil, nil, false},   -- Maus verlaesst den oberen Bildschirm
}

local M = {}
function M.mouse(frame)
  local p = PATH[1]
  for _, k in ipairs(PATH) do
    if frame >= k[1] then p = k end
  end
  if p[2] == nil then
    return { x = -1, y = -1, inside_touch = false, down = false, over_window = false,
             top_x = -1, top_y = -1, inside_top = false }
  end
  return { x = p[2] - 40, y = p[3] - 240, inside_touch = false, down = p[4], over_window = true,
           top_x = p[2], top_y = p[3], inside_top = true }
end
return M
