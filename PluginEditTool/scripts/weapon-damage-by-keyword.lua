-- Requires a source and a target plugin: scales WEAP damage for a KEYWORD (edit both).
local KEYWORD, FACTOR = "WeaponTypeRifle", 1.25
Signatures = { "WEAP" }

local function findField(r, part)
  for _, path in ipairs(r:Fields()) do
    if path:lower():find(part, 1, true) then return path end
  end
end

local target

function Initialize()
  target = TargetFile()
end

function Process(r)
  local keywords = findField(r, "keyword")
  if not keywords or not ContainsText(tostring(r:Get(keywords) or ""), KEYWORD) then return end
  local damage = findField(r, "damage")
  local old = damage and r:GetNumber(damage)
  if not old then return end
  local changed = r:CopyAsOverride(target)
  changed:Set(damage, math.floor(old * FACTOR + 0.5))
  Log("%s %s: %s -> %s", r:FormID(), r:EditorID(), old, math.floor(old * FACTOR + 0.5))
end
