-- Requires selected records and a target plugin: adds KEYWORD as an override.
local KEYWORD = "ObjectTypeWeapon"
local target

function Initialize()
  target = TargetFile()
end

function Process(r)
  local changed = r:CopyAsOverride(target)
  changed:AddToList("Keywords", KEYWORD)
  Log("added %s to %s %s", KEYWORD, r:FormID(), r:EditorID())
end
