---
title: "Check for errors"
description: "Find broken links, bad master indexes and other problems in a plugin, in the editor or from a command line."
section: "Plugins"
order: 40
---

There are two checkers, and they do not report the same things. Use the editor's one while you work and the command-line one in a build script.

## In the editor

1. Right-click any record in the plugin.
2. In the plugin section of the menu choose **Check for errors**.
3. Read the status message: either "No errors found in <plugin>." or a count of errors and warnings followed by up to 20 findings. Each line shows the severity, a code, the FormKey and a message.

The check is read-only. It uses Radicle's load-order check across your loaded plugins and reports on the plugin you chose, up to 500 findings by default. A separate Problems list for the open record has a code filter and says "No problems found." when clean.

Codes include `invalid_master_index`, `unresolved_link`, `wrong_target_type`, `deleted_target`, `circular_leveled_list`, `duplicate_form_id`, `invalid_condition`, `injected_record`, and a family of dialogue and scene checks such as `scene_parent_quest_missing`.

Related items in the same menu: **Check circular leveled lists**, **Build reachable info** and **LOOT cleaning report**.

## From a command line

`--check` opens no window and needs no MO2 profile:

```text
FO4RecordEditor.exe --check MyMod.esp [--contract contract.json] [--json] [--strict] [--scripts <dir>]
```

| Option | Effect |
| --- | --- |
| `--json` | Print a machine-readable report. |
| `--strict` | Fail on warnings as well as errors. |
| `--contract` | Pin things you expect, in a JSON file. |
| `--scripts` | Folder of compiled `.pex` files to compare with the plugin's scripts. |

Exit status is `0` when clean, `1` when there are findings, `2` when the check could not run. Master and load-order checks are reported as skipped when there is no profile.

It reports duplicate and out-of-range FormIDs, a `nextObjectId` that disagrees with the file, missing required subrecords, scripts that disagree with their compiled `.pex`, and any contract you set. Its codes are in upper case, for example `DUPLICATE_FORM_ID` and `MASTER_MISSING`. The same checker is the MCP tool `validate_plugin`.

Because the two checkers use different code sets, a plugin can pass one and fail the other. Run both before you release.
