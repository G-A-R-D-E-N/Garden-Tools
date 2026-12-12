#include "LuaHost.hpp"

namespace fo4ide::script {
namespace {

const char* const kChunk1 = R"LUAPRELUDE(
local X = ...
local xe = X.xe
local call = xe.call
local NULL = xe.null

local function lower(s) return (tostring(s):lower()) end
local function normName(name)
  local ext = lower(name):sub(-4)
  if ext == ".esp" or ext == ".esm" or ext == ".esl" then return name end
  return name .. ".esp"
end
local function fail(message) error(message, 0) end
X.lower, X.normName, X.fail = lower, normName, fail

local File, Record = {}, {}
File.__index, Record.__index = File, Record
X.File, X.Record = File, Record

local files, byName, loaded = {}, {}, false
local function loadFiles()
  files, byName = {}, {}
  local rows = call("backend.GetActivePlugins", {}) or {}
  for i, row in ipairs(rows) do
    local f = setmetatable({
      name = row.Name, index = row.LoadOrder or (i - 1), editable = row.Editable == true,
      kind = row.Kind, localized = row.Localized == true,
    }, File)
    files[#files + 1] = f
    byName[lower(f.name)] = f
  end
  loaded = true
end
local function allFiles()
  if not loaded then loadFiles() end
  return files
end
local function fileNamed(name)
  if not loaded then loadFiles() end
  return byName[lower(name)]
end
local function registerFile(f)
  allFiles()
  f.index = #files
  files[#files + 1] = f
  byName[lower(f.name)] = f
end
X.loadFiles, X.allFiles, X.fileNamed, X.registerFile = loadFiles, allFiles, fileNamed, registerFile

local function newRecord(file, key, sig, edid, cols, cells, editable)
  return setmetatable({
    file = file, key = key, sig = sig, edid = edid or "",
    _cols = cols, _cells = cells, _editable = editable,
  }, Record)
end
X.newRecord = newRecord

local matrices, matrixCount = {}, 0
local function matrixFor(key)
  local entry = matrices[key]
  if entry == nil then
    if matrixCount >= 64 then matrices, matrixCount = {}, 0 end
    local data = call("backend.GetConflictMatrix", { key })
    if type(data) == "table" and data.Rows then
      local names = {}
      for i, row in ipairs(data.Rows) do names[i] = row.Field end
      entry = { data = data, names = names }
    else
      entry = false
    end
    matrices[key] = entry
    matrixCount = matrixCount + 1
  end
  return entry or nil
end
local function invalidate(rec)
  rec._cells = nil
  matrices[rec.key] = nil
end
X.matrixFor, X.invalidate = matrixFor, invalidate

local function pick(names, path)
  local lp = lower(path)
  local suffix = "\\" .. lp
  local found
  for i, name in ipairs(names) do
    local ln = lower(name)
    if ln == lp then return i end
    if not found and ln:sub(-#suffix) == suffix then found = i end
  end
  return found
end
X.pick = pick

local function column(entry, fileName)
  local want = lower(fileName)
  for i, name in ipairs(entry.data.Plugins or {}) do
    if lower(name) == want then return i end
  end
end

local function resolve(rec, path)
  path = tostring(path)
  if path == "EDID" or lower(path) == "editorid" then return "EDID", rec.edid, true end
  if rec.dry then return nil end
  if rec._cells and rec._cols then
    local i = pick(rec._cols, path)
    if i then return rec._cols[i], rec._cells[i], rec._editable ~= nil and rec._editable[i] == true end
  end
  local entry = matrixFor(rec.key)
  if not entry then return nil end
  local col = column(entry, rec.file.name)
  if not col then return nil end
  local i = pick(entry.names, path)
  if not i then return nil end
  local row = entry.data.Rows[i]
  return row.Field, (row.Values or {})[col], row.Editable ~= nil and (row.Editable or {})[col] == true
end
X.resolve = resolve

local function valueText(v)
  if v == nil then return "" end
  if type(v) == "number" then
    local whole = math.tointeger(v)
    if whole then return tostring(whole) end
    return string.format("%.9g", v)
  end
  return tostring(v)
end
X.valueText = valueText

function X.read(rec, path)
  local _, value = resolve(rec, path)
  return value
end

function X.write(rec, path, value)
  local text = valueText(value)
  if rec.dry then
    call("backend.SetField", { rec.file.name, rec.key, tostring(path), text })
    return
  end
  local full, _, editable = resolve(rec, path)
  if not full then
    if tostring(path):find("\\", 1, true) then full = tostring(path) else fail("no field '" .. tostring(path) .. "' on " .. rec.key) end
  elseif editable == false then
    fail("field '" .. full .. "' is not editable on " .. rec.key)
  end
  call("backend.SetField", { rec.file.name, rec.key, full, text })
  if full == "EDID" then rec.edid = text end
  invalidate(rec)
end

function X.fieldNames(rec)
  local out = {}
  if rec.dry then return out end
  local entry = matrixFor(rec.key)
  if entry then
    for i, name in ipairs(entry.names) do
      local row = entry.data.Rows[i]
      if row.Group == "Semantic" then out[#out + 1] = name end
    end
  end
  return out
end

local PAGE = 500
function X.eachRecord(file, sig, fn, onPage)
  if file.dry then return true end
  local offset = 0
  while true do
    local page = call("backend.GetRecordsGrid", { file.name, sig, PAGE, offset })
    local rows = type(page) == "table" and page.rows or nil
    if not rows or #rows == 0 then return true end
    local cols = page.columns or {}
    for _, row in ipairs(rows) do
      if fn(newRecord(file, row.formKey, sig, row.editorId, cols, row.cells, row.editable)) == false then
        return false
      end
    end
    offset = offset + #rows
    if onPage then onPage(#rows) end
    if offset >= (page.total or 0) then return true end
  end
end

function X.recordTypes(file)
  local out, counts = {}, {}
  if file.dry then return out, counts end
  for _, text in ipairs(call("backend.GetPluginRecordTypes", { file.name }) or {}) do
    local sig, n = tostring(text):match("^(%S+)%s*%((%d+)%)")
    if sig then
      out[#out + 1] = sig
      counts[sig] = tonumber(n)
    end
  end
  return out, counts
end

function X.fromWinnerRow(row)
  local f = row.Plugin and fileNamed(row.Plugin)
  if not f then return nil end
  return newRecord(f, row.FormKey, row.Type or row.Signature, row.EditorID or row.EditorId)
end

function X.byKey(key, preferred)
  local details = call("backend.GetRecordDetails", { key })
  if type(details) ~= "table" then return nil end
  local f = preferred or fileNamed(details.Winner or details.File or "")
  if not f then return nil end
  return newRecord(f, details.FormKey or key, details.Signature, details.EditorId)
end
)LUAPRELUDE";

const char* const kChunk2 = R"LUAPRELUDE(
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
)LUAPRELUDE";

const char* const kChunk3 = R"LUAPRELUDE(
local X = ...
local xe = X.xe
local pcall, rawget, type, tostring, ipairs, error = pcall, rawget, type, tostring, ipairs, error
local opts = X.options

local function stops(result)
  return result == false or (type(result) == "number" and result ~= 0)
end

local function hook(name)
  local fn = rawget(_G, name)
  if type(fn) == "function" then return fn end
  return nil
end

local function guarded(rec, fn)
  local ok, result = pcall(fn, rec)
  if not ok then
    error(tostring(result) .. " (while processing " .. tostring(rec.key) .. ")", 0)
  end
  return result
end

local function wants(list, sig)
  if type(list) ~= "table" or #list == 0 then return true end
  for _, s in ipairs(list) do
    if s == sig then return true end
  end
  return false
end

local function run()
  local initialize, process = hook("Initialize"), hook("Process")
  local finalize, filter = hook("Finalize"), hook("Filter")
  local halted = false

  local function visit(rec)
    if filter and not guarded(rec, filter) then return true end
    xe.count()
    if process and stops(guarded(rec, process)) then
      halted = true
      return false
    end
    return true
  end

  if initialize and stops(initialize()) then halted = true end

  if not halted and #opts.formKeys > 0 then
    local source = opts.sourcePlugin ~= "" and X.fileNamed(opts.sourcePlugin) or nil
    for i, key in ipairs(opts.formKeys) do
      local rec = X.byKey(key, source)
      if rec then
        if not visit(rec) then break end
      else
        xe.log("record not found: " .. tostring(key))
      end
      xe.progress(i, #opts.formKeys, "")
    end
  elseif not halted and opts.sourcePlugin ~= "" then
    local file = X.fileNamed(opts.sourcePlugin)
    if not file then error("source plugin is not loaded: " .. opts.sourcePlugin, 0) end
    local types, counts = X.recordTypes(file)
    local chosen, total = {}, 0
    local listed = rawget(_G, "Signatures") or opts.signatures
    for _, sig in ipairs(types) do
      if wants(listed, sig) then
        chosen[#chosen + 1] = sig
        total = total + counts[sig]
      end
    end
    local done = 0
    for _, sig in ipairs(chosen) do
      local finished = X.eachRecord(file, sig, visit, function(n)
        done = done + n
        xe.progress(done, total, sig)
      end)
      if not finished then break end
    end
  end

  if finalize then finalize() end
end

return run
)LUAPRELUDE";

const char* const kChunks[] = {kChunk1, kChunk2, kChunk3};

}

const char* const* preludeChunks(std::size_t& count) noexcept {
    count = sizeof(kChunks) / sizeof(kChunks[0]);
    return kChunks;
}

}
