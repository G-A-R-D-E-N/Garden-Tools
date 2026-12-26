-- Requires a source plugin: logs FormID, EditorID and Signature of every record.
local count = 0

function Initialize()
  Log("FormID\tEditorID\tSignature")
end

function Process(r)
  count = count + 1
  Log("%s\t%s\t%s", r:FormID(), r:EditorID(), r:Signature())
end

function Finalize()
  Log("%d records", count)
end
