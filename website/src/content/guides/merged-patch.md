---
title: "Merged patch and conflict patches"
description: "Forward the winning version of every contested record into a patch plugin."
section: "Plugins"
order: 45
---

A patch plugin carries the winning version of records that several plugins change. FO4IDE has two ways to build one.

## By hand, from the Conflicts panel

1. Run **Scan Conflicts** ([Loading plugins](/guides/load-order/)).
2. In the Conflicts panel select the records you want.
3. Click **Copy selected -> patch**. The dialog is titled "Copy N record(s) as override" and the default target is `ConflictPatch.esp`.
4. Answer the prompts if they appear. **Overwrite existing overrides?** and **Overrides will not win** each ask for a decision.
5. Save the patch from a record's context menu, then enable it in MO2 and place it last.

The patch is created in `<MO2 mods>\FO4IDE New Plugins` unless you set **New Plugin Folder** in Settings.

## For a whole load order, with MCP

Merging every conflict is available as the MCP tool `create_merged_patch`. It has no button in the editor. See [MCP automation](/guides/mcp-automation/) for how to connect a client.

| Argument | Meaning |
| --- | --- |
| `plugins` | Comma-separated plugins to merge. Empty means every loaded plugin except the patch. |
| `patch_plugin` | Name of the patch. `.esp` is added if you give no extension. |
| `apply` | `false` is a dry run. `true` writes. |

You need at least two source plugins. A dry run reports "DRY RUN: N conflicting record(s) across M plugin(s) would be forwarded", with counts per winner. Applying copies each contested record from its winner as an override, up to 5000 records, and tells you to make sure the patch loads last. Then save it with `save_plugin`.

## Limits

- Each winning record is forwarded whole. There is no field-by-field merge.
- We found no union merge for leveled lists or form lists in the code, so do not expect one.
- You must enable the patch and put it last in MO2 yourself.
