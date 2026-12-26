local X = ...
local xe = X.xe
local pcall = pcall
local opts = X.options
local call = xe.call
local NULL = xe.null
local lower, normName, fail = X.lower, X.normName, X.fail
local File, Record = X.File, X.Record
local allFiles, fileNamed, newRecord = X.allFiles, X.fileNamed, X.newRecord

local function join(...)
  local parts = table.pack(...)
  for i = 1, parts.n do parts[i] = tostring(parts[i]) end
  return table.concat(parts, "\t", 1, parts.n)
end
function print(...) xe.log(join(...)) end
function AddMessage(text) xe.log(tostring(text)) end
function Log(fmt, ...) xe.log(string.format(tostring(fmt), ...)) end
function Progress(done, total, text) xe.progress(done, total or 0, text or "") end
function IsDryRun() return xe.isDry() end
function Stopped() return xe.stopped() end
function IntToHex(value, digits) return string.format("%0" .. tostring(digits or 1) .. "X", value) end
function ContainsText(text, part) return lower(text):find(lower(part), 1, true) ~= nil end
function StartsText(part, text) return lower(text):sub(1, #part) == lower(part) end
function EndsText(part, text) return part == "" or lower(text):sub(-#part) == lower(part) end
function Trim(text) return (tostring(text):gsub("^%s+", ""):gsub("%s+$", "")) end
function Split(text, separator)
  local out, start = {}, 1
  text, separator = tostring(text), separator or ","
  while true do
    local a, b = text:find(separator, start, true)
    if not a then out[#out + 1] = text:sub(start) break end
    out[#out + 1] = text:sub(start, a - 1)
    start = b + 1
  end
  return out
end

function Files() return allFiles() end
function FileCount() return #allFiles() end
function FileByIndex(i) return allFiles()[i + 1] end
function FileByName(name) return fileNamed(name) end
function GetFileName(f) return f.name end
function GetLoadOrder(f) return f.index end

function File:Name() return self.name end
function File:IsEditable() return self.editable end
function File:RecordTypes() return (X.recordTypes(self)) end
function File:RecordCount(sig)
  local types, counts = X.recordTypes(self)
  if sig then return counts[sig] or 0 end
  local total = 0
  for _, n in pairs(counts) do total = total + n end
  return total
end
function File:Records(sig)
  local out = {}
  local types = sig and { sig } or X.recordTypes(self)
  for _, s in ipairs(types) do
    X.eachRecord(self, s, function(rec) out[#out + 1] = rec end)
  end
  return out
end
function File:Masters()
  local out = {}
  if self.dry then return out end
  local info = call("masters.List", { self.name })
  for _, m in ipairs(type(info) == "table" and info.masters or {}) do out[#out + 1] = m.name end
  return out
end
function File:HasMaster(name)
  for _, m in ipairs(self:Masters()) do
    if lower(m) == lower(name) then return true end
  end
  return false
end
function File:AddMaster(name)
  if self:HasMaster(name) then return false end
  call("backend.AddMasters", { self.name, normName(name) })
  return true
end

function AddNewFile(name)
  name = normName(name)
  local existing = fileNamed(name)
  if existing then return existing end
  local _, dry = call("backend.CreatePlugin", { name })
  if dry then
    local stand = setmetatable({ name = name, editable = true, dry = true }, File)
    X.registerFile(stand)
    return stand
  end
  X.loadFiles()
  return fileNamed(name) or fail("could not create " .. name)
end
X.addNewFile = AddNewFile
function TargetFile()
  if opts.targetPlugin == "" then fail("no target plugin was chosen for this run") end
  return AddNewFile(opts.targetPlugin)
end
function SourceFile()
  if opts.sourcePlugin == "" then return nil end
  return fileNamed(opts.sourcePlugin)
end
function AddMasterIfMissing(f, name) return f:AddMaster(name) end
function GetMasters(f) return f:Masters() end
function RecordCount(f, sig) return f:RecordCount(sig) end

local function wrapRows(rows, make)
  local out = {}
  for _, row in ipairs(rows or {}) do
    local rec = make(row)
    if rec then out[#out + 1] = rec end
  end
  return out
end

function Records(sig, filter)
  local out, offset = {}, 0
  while true do
    local rows = call("backend.GetRecordsOfType", { sig, filter or "", 2000, offset })
    if type(rows) ~= "table" or #rows == 0 then break end
    for _, row in ipairs(rows) do
      local rec = X.fromWinnerRow(row)
      if rec then out[#out + 1] = rec end
    end
    offset = offset + #rows
    if #rows < 2000 then break end
  end
  return out
end

function Search(text, sig, limit)
  local rows = call("backend.SearchRecords", { text or "", sig or "", "", "", "", "", "", "", limit or 100 })
  return wrapRows(rows, function(row)
    local rec = X.fromWinnerRow(row)
    if rec then return rec end
    if not row.FormKey then return nil end
    return X.byKey(row.FormKey)
  end)
end

function RecordByEditorID(edid)
  local ok, row = pcall(call, "backend.ResolveEditorId", { edid })
  if not ok or type(row) ~= "table" then return nil end
  return X.fromWinnerRow(row)
end

function RecordByFormID(id)
  if type(id) == "string" and id:find(":", 1, true) then return X.byKey(id) end
  local number = type(id) == "number" and id or tonumber(id, 16) or tonumber(id)
  if not number then return nil end
  local f = allFiles()[(number >> 24) + 1]
  if not f then return nil end
  return X.byKey(string.format("%06X:%s", number & 0xFFFFFF, f.name))
end

function Record:EditorID() return self.edid end
function Record:Signature() return self.sig end
function Record:FormID() return self.key end
function Record:File() return self.file end
function Record:Get(path) return X.read(self, path) end
function Record:GetNumber(path) return tonumber(X.read(self, path)) end
function Record:Has(path) return X.resolve(self, path) ~= nil end
function Record:Set(path, value) X.write(self, path, value) end
function Record:Fields() return X.fieldNames(self) end
function Record:Name() return X.read(self, "Full") or "" end
function Record:SetName(text)
  call("backend.SetRecordName", { self.file.name, self.key, tostring(text) })
  X.invalidate(self)
end
function Record:SetEditorID(text) X.write(self, "EDID", text) end
function Record:SetFlags(flags)
  local function pick(name) if flags[name] == nil then return NULL end return flags[name] end
  call("records.SetRecordFlags", { self.file.name, self.key, pick("persistent"), pick("visibleWhenDistant"),
    pick("initiallyDisabled"), pick("deleted") })
end
function Record:AddToList(field, value)
  call("backend.AddListItem", { self.file.name, self.key, tostring(field), tostring(value) })
  X.invalidate(self)
end
function Record:RemoveFromList(field, value)
  call("backend.RemoveListItem", { self.file.name, self.key, tostring(field), tostring(value) })
  X.invalidate(self)
end
function Record:FormListEntries()
  local rows = call("backend.GetFormListEntries", { self.file.name, self.key })
  if type(rows) ~= "table" then return {} end
  return type(rows.entries) == "table" and rows.entries or rows
end
function Record:AddFormListEntry(entry)
  call("backend.AddFormListEntry", { self.file.name, self.key, tostring(entry) })
  X.invalidate(self)
end
function Record:RemoveFormListEntry(index)
  call("backend.RemoveFormListEntry", { self.file.name, self.key, index })
  X.invalidate(self)
end
function Record:Remove()
  call("backend.DeleteRecord", { self.file.name, self.key })
  X.invalidate(self)
end

local function versions(rec)
  if rec.dry then return nil end
  local entry = X.matrixFor(rec.key)
  return entry and entry.data.Plugins or nil
end
local function versionAt(rec, i)
  local list = versions(rec)
  local f = list and list[i] and fileNamed(list[i])
  if not f then return nil end
  return newRecord(f, rec.key, rec.sig, rec.edid)
end
function Record:OverrideCount()
  local list = versions(self)
  return list and math.max(#list - 1, 0) or 0
end
function Record:OverrideByIndex(i) return versionAt(self, i + 1) end
function Record:Master()
  return versionAt(self, 1) or self
end
function Record:Winner()
  local list = versions(self)
  return list and versionAt(self, #list) or self
end
function Record:IsWinner()
  local list = versions(self)
  return not list or lower(list[#list]) == lower(self.file.name)
end
function Record:IsMaster()
  local list = versions(self)
  return not list or lower(list[1]) == lower(self.file.name)
end
function Record:ReferencedBy()
  local rows = call("backend.GetReferencedBy", { self.key })
  return wrapRows(rows, function(row)
    local f = row.Plugin and fileNamed(row.Plugin)
    if not f then return nil end
    return newRecord(f, row.FormKey, row.Type, row.EditorID)
  end)
end

function Record:CopyTo(file, asNew, newEditorId)
  if asNew then
    local result, dry = call("backend.CopyAsNewRecord", { self.file.name, self.key, file.name, newEditorId or "", "" })
    if dry then
      return setmetatable({ file = file, key = "(new)", sig = self.sig, edid = newEditorId or self.edid, dry = true }, Record)
    end
    local key = tostring(result):match("NEW record (%x+:[^%s%(]+)")
    if not key then fail("copy as new did not report the new record: " .. tostring(result)) end
    return X.byKey(key, file)
  end
  local _, dry = call("backend.CopyAsOverride", { self.file.name, self.key, file.name, false, true })
  local rec = newRecord(file, self.key, self.sig, self.edid)
  rec.dry = dry and true or nil
  if not dry then X.invalidate(rec) end
  return rec
end
function Record:CopyAsOverride(file) return self:CopyTo(file, false) end
function Record:CopyAsNew(file, newEditorId) return self:CopyTo(file, true, newEditorId) end

function File:AddRecord(sig, editorId, payload)
  payload = payload or { schema = true, editorId = editorId }
  if payload.editorId == nil then payload.editorId = editorId end
  local info, dry = call("backend.CreateRecord", { self.name, sig, payload })
  if dry then
    return setmetatable({ file = self, key = "(new)", sig = sig, edid = editorId or "", dry = true }, Record)
  end
  if type(info) ~= "table" or not info.formKey then fail("could not create " .. tostring(sig)) end
  return newRecord(self, info.formKey, sig, editorId)
end
function AddRecord(file, sig, editorId, payload) return file:AddRecord(sig, editorId, payload) end

function EditorID(r) return r.edid end
function Signature(r) return r.sig end
function FormID(r) return r.key end
function GetFile(r) return r.file end
function FullName(r) return r:Name() end
function GetElementEditValues(r, path) return r:Get(path) end
function GetElementNativeValues(r, path)
  local value = r:Get(path)
  return tonumber(value) or value
end
function SetElementEditValues(r, path, value) r:Set(path, value) end
function SetElementNativeValues(r, path, value) r:Set(path, value) end
function ElementExists(r, path) return r:Has(path) end
function WinningOverride(r) return r:Winner() end
function MasterOrSelf(r) return r:Master() end
function OverrideCount(r) return r:OverrideCount() end
function OverrideByIndex(r, i) return r:OverrideByIndex(i) end
function IsWinningOverride(r) return r:IsWinner() end
function IsMaster(r) return r:IsMaster() end
function ReferencedBy(r) return r:ReferencedBy() end
function RemoveRecord(r) r:Remove() end
function wbCopyElementToFile(r, file, asNew, _, newEditorId) return r:CopyTo(file, asNew, newEditorId) end
function CopyAsOverride(r, file) return r:CopyTo(file, false) end
function CopyAsNew(r, file, newEditorId) return r:CopyTo(file, true, newEditorId) end
function AddToList(r, field, value) r:AddToList(field, value) end
function RemoveFromList(r, field, value) r:RemoveFromList(field, value) end
function SetFlags(r, flags) r:SetFlags(flags) end
