---
id: lua-scripting
title: Lua scripting
summary: Automate plugin edits with Lua scripts, using xEdit-style names and plain Lua tables. Covers the lifecycle, the API reference, dry runs, limits and the command line.
---

# Lua scripting

Scripts are plain Lua 5.4. Open Apply Script, stay on the Lua tab, pick a script from the library (or write one), choose a source plugin and a target plugin, then press Dry run. A dry run logs every write the script would make and changes nothing. Turn Dry run off to make a real run. Tick "Save after run" to write the target plugin to disk (a .bak copy is made first). Without it the edits stay in memory like any other edit.

The same engine runs from the command line:

    FO4RecordEditor.exe --script my.lua --plugin Mod.esp --master Fallout4.esm --dry-run

`--plugin` is the plugin the script edits and iterates (it is both source and target there), `--master` loads read-only context first, a real run saves the plugin with a .bak copy, `--no-save` keeps the edits in memory, `--max-writes` sets the cap and `--json` prints the summary as JSON. The exit status is 0 when the run completed, 1 when the script failed or hit a limit and 2 when it could not start.

The same engine is available to MCP clients through the `run_script` tool.

## Lifecycle

Define any of these globals. All are optional.

| Function | Called |
|---|---|
| `Initialize()` | once, before the first record |
| `Filter(record)` | per record; return true to keep it, false or nil to skip it |
| `Process(record)` | per record that passed the filter |
| `Finalize()` | once at the end (also after `Process` returned false) |

Return false (or a non-zero number) from `Initialize` or `Process` to stop the run early. Set the global `Signatures = { "WEAP", "ARMO" }` to limit which record types are visited. Records come from the source plugin; when the run is given a list of FormKeys (the FormKeys box in the panel or the MCP `formKeys` option) only those are visited.

## Writing rules

- Scripts write only to the target plugin, or to a plugin they create with `AddNewFile`. Writing to any other plugin raises an error.
- `record:CopyAsOverride(file)` copies a record into a file and returns the copy in that file. Edit the copy.
- Every write counts toward the write cap (default 10000). Reaching it stops the run.
- A dry run returns stand-in records, so scripts keep working but nothing is written.
- Errors stop the run and are shown in the log with the record that caused them. `pcall` cannot swallow a stop, a time limit or the write cap.

## Files

| Call | Result |
|---|---|
| `Files()`, `FileCount()` | all loaded plugins, in load order |
| `FileByName(name)`, `FileByIndex(i)` | one plugin or nil |
| `TargetFile()`, `SourceFile()` | the plugins chosen for the run |
| `AddNewFile(name)` | an existing or newly created plugin |
| `file:Name()`, `file:IsEditable()` | name, editable flag |
| `file:RecordTypes()`, `file:RecordCount([sig])` | record types and counts |
| `file:Records([sig])` | table of records |
| `file:Masters()`, `file:HasMaster(name)`, `file:AddMaster(name)` | master list |
| `file:AddRecord(sig, editorId[, payload])` | a new record |

## Records

| Call | Result |
|---|---|
| `Records(sig[, filter])` | winning records of a type |
| `Search(text[, sig, limit])` | records matching text; `limit` defaults to 100 |
| `RecordByEditorID(edid)`, `RecordByFormID(key)` | one record or nil |
| `record:EditorID()`, `:Signature()`, `:FormID()`, `:File()`, `:Name()` | identity |
| `record:Get(path)`, `:GetNumber(path)`, `:Has(path)` | read a field |
| `record:Set(path, value)` | write a field |
| `record:Fields()` | names of the editable fields |
| `record:SetEditorID(text)`, `:SetName(text)`, `:SetFlags{ persistent = true }` | common edits |
| `record:AddToList(field, value)`, `:RemoveFromList(field, value)` | list fields such as keywords |
| `record:FormListEntries()`, `:AddFormListEntry(entry)`, `:RemoveFormListEntry(index)` | form lists; the remove index counts from 0 |
| `record:CopyAsOverride(file)`, `:CopyAsNew(file, newEditorId)` | copy into a file |
| `record:Remove()` | delete the record |
| `record:OverrideCount()`, `:OverrideByIndex(i)`, `:Master()`, `:Winner()`, `:IsWinner()`, `:IsMaster()` | override chain |
| `record:ReferencedBy()` | records that point here |

Field paths are the names shown in the record grid; the last part is enough (`"Damage"` finds `DNAM\Damage`). `Get` returns text; use `GetNumber` for numbers.

## xEdit-style names

For people coming from xEdit scripts these global functions mirror the method forms: `EditorID(r)`, `Signature(r)`, `FormID(r)`, `GetFile(r)`, `GetElementEditValues(r, path)`, `GetElementNativeValues(r, path)`, `SetElementEditValues(r, path, value)`, `SetElementNativeValues(r, path, value)`, `ElementExists(r, path)`, `WinningOverride(r)`, `MasterOrSelf(r)`, `OverrideCount(r)`, `OverrideByIndex(r, i)`, `IsWinningOverride(r)`, `IsMaster(r)`, `ReferencedBy(r)`, `RemoveRecord(r)`, `wbCopyElementToFile(r, file, asNew, _, newEditorId)`, `AddRecord(file, sig, editorId)`, `AddMasterIfMissing(file, name)`, `GetFileName(f)`, `GetLoadOrder(f)`, `GetMasters(f)`, `RecordCount(f)`, `FullName(r)`.

## Helpers

`Log(format, ...)` writes a formatted line (`print(...)` and `AddMessage(text)` also log). `Progress(done, total, text)` updates the progress bar. `IsDryRun()` and `Stopped()` report run state. Text helpers: `ContainsText`, `StartsText`, `EndsText`, `Trim`, `Split(text, separator)`, `IntToHex(value, digits)`.

## Sandbox and limits

The standard `io`, `os`, `package`, `debug` and `coroutine` libraries are not available, nor are `load`, `loadfile`, `dofile`, `collectgarbage` and `string.dump`. Scripts see only `base`, `table`, `string`, `math` and `utf8`. A run stops after its time limit (default 600 seconds), at 256 MiB of script memory, or when you press Stop. A pathological string pattern is the one thing that cannot be interrupted before it returns.

## Examples

Five scripts ship in the `scripts` folder next to the program, and show in the library: list ITMs, rename an EditorID prefix, scale weapon damage by keyword, add a keyword to selected records, and export FormIDs and EditorIDs. Your own scripts are saved in the `scripts` folder under your settings folder.

    function Process(record)
      if record:Signature() == "WEAP" and StartsText("Old_", record:EditorID()) then
        local copy = record:CopyAsOverride(TargetFile())
        copy:SetEditorID("New_" .. record:EditorID():sub(5))
      end
    end
