---
title: "MCP automation"
description: "Run FO4IDE as an MCP server so a client can open plugins, inspect records, validate and edit."
section: "Automation"
order: 80
---

FO4IDE can run as an MCP server over stdio. The AI model and the conversation belong to your MCP client. FO4IDE provides the tools and does the work on your plugins.

## Start the server

```text
FO4RecordEditor.exe --mcp
```

No window opens. The server speaks line-delimited JSON-RPC on standard input and output, and it advertises tools only (no prompts or resources).

| Option | Effect |
| --- | --- |
| `--mo2 <instance>` | Load the active profile of an MO2 instance on the first tool call. |
| `--health` | Print a JSON status and exit. |
| `--attach` | Forward tool calls to a running desktop editor so edits share its undo stack. |

Without `--mo2` the server starts empty. The `open_plugin` tool loads a plugin by path.

## Configure your client

Add an entry to your client's MCP configuration. The package includes `mcp.sample.json`.

```jsonc
{
  "mcpServers": {
    "fo4editor": {
      "type": "stdio",
      "command": "C:\\Tools\\FO4RecordEditor\\FO4RecordEditor.exe",
      "args": ["--mcp", "--mo2", "C:\\Modlists\\My Modlist"]
    }
  }
}
```

For **OpenCode** (`opencode.json`, sample shipped as `opencode.sample.json`), use `mcp` with `type: "local"` and a `command` array:

```jsonc
{
  "$schema": "https://opencode.ai/config.json",
  "mcp": {
    "fo4editor": {
      "type": "local",
      "command": [
        "C:\\Tools\\FO4RecordEditor\\FO4RecordEditor.exe",
        "--mcp",
        "--mo2",
        "C:\\Modlists\\My Modlist"
      ],
      "enabled": true,
      "timeout": 360000
    }
  }
}
```

Restart or reconnect the client, then ask it to call `list_plugins`. If you replace the executable, stop every running `FO4RecordEditor.exe` first.

## The tool surface

The documentation counts 364 tools and a static count of the source gives 367, so treat it as more than 360. They fall into groups:

- Plugins and records: `list_plugins`, `open_plugin`, `get_record`, `search_records`, `set_field`, `create_record`, `save_plugin`.
- Validation: `validate_plugin`, `check_for_errors`, `check_circular_leveled_lists`, `loot_cleaning_report`.
- Cleaning and patching: `clean_plugin`, `clean_unused_masters`, `create_merged_patch`, `resolve_conflict`.
- Papyrus: `compile_papyrus`, `decompile_papyrus`, `papyrus_check`, and the `graph_*` tools.
- NIF, materials and HKX: `nif_inspect`, `nif_verify`, `material_inspect`, and the `hkx_*` tools.
- Archives and audio: `archive_list`, `archive_extract_all`, `archive_pack`, `audio_convert_to_xwm`.
- Cells and layout: `place_reference`, `render_cell_preview`, `build_room`.

Your client can list the exact set with `tools/list`. The full reference is `docs\MCP_SETUP.md` in the FO4IDE package.

## How writes are kept safe

These rules are enforced in FO4IDE, not by the client.

- Edits stay in memory until you call `save_plugin`. A call that fails validation leaves nothing half applied, and `discard_plugin` reloads from disk.
- Saves are atomic. A file changed on disk since it was loaded is not overwritten.
- Official plugins, DLC, `cc*` plugins and anything in the game Data folder refuse edits.
- New plugins go only to the new-plugin folder, and existing files are never overwritten.
- `backup_plugin` writes a timestamped `.bak` next to the plugin.
- Every path argument must resolve inside an allowed folder: your Fallout 4 and Data folders, your MO2 instance, and any folder in `FO4IDE_MCP_ALLOWED_ROOTS`. Network and device paths, `..` segments and executable file types are refused.

Unproven structures fail closed: `create_record` builds only record types with a verified layout.

## Check a plugin without a client

`--check` runs the same validator as `validate_plugin` from a command line. See [Check for errors](/guides/check-for-errors/).
