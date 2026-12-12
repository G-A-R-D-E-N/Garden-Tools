-- Requires a source plugin: lists records identical to their master (ITMs).
local found, total = 0, 0

function Process(r)
  total = total + 1
  if r:IsMaster() then return end
  local master = r:Master()
  local fields = r:Fields()
  if #fields == 0 then return end
  for _, path in ipairs(fields) do
    if tostring(r:Get(path)) ~= tostring(master:Get(path)) then return end
  end
  found = found + 1
  Log("ITM %s  %s  %s", r:FormID(), r:Signature(), r:EditorID())
end

function Finalize()
  Log("%d of %d records are identical to their master", found, total)
end
