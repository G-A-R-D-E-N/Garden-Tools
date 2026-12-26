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
