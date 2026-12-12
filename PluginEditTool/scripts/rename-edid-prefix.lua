-- Requires a source and a target plugin: replaces an EditorID prefix (edit OLD and NEW).
local OLD, NEW = "MyMod_", "MyMod2_"
local target

function Initialize()
  target = TargetFile()
end

function Process(r)
  local edid = r:EditorID()
  if not StartsText(OLD, edid) then return end
  local changed = r:CopyAsOverride(target)
  local name = NEW .. edid:sub(#OLD + 1)
  changed:SetEditorID(name)
  Log("%s -> %s", edid, name)
end
