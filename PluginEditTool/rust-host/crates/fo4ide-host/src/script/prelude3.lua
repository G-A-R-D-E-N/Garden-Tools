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
