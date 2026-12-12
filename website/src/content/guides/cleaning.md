---
title: "Cleaning plugins: ITM and UDR"
description: "Remove identical-to-master records, undelete and disable deleted references, and clean unused masters."
section: "Plugins"
order: 36
---

Cleaning removes records that do nothing or that break things. FO4IDE stages every change in memory. Nothing reaches disk until you save the plugin, so you can review the result first.

All three actions below are in the record context menu, in the plugin section. You cannot clean a read-only plugin.

## Remove identical-to-master records (ITM)

An ITM record is a copy of a master's record with no changes. It adds nothing and can hide real overrides.

1. Right-click a record in the plugin and choose **Remove identical to master...**.
2. FO4IDE scans and shows a dry-run preview. The preview lists up to 50 records.
3. Read it, then confirm with **Remove**.
4. Save the plugin.

The scan stops at 2000 records by default.

## Clean deleted records (UDR)

A deleted placed reference can crash the game. The usual repair is to undelete the reference and disable it.

1. Right-click and choose **Clean (UDR)**, or use **Actions**, then **Clean UDR**.
2. Confirm. The dialog says: This undeletes and disables every deleted record in the plugin.
3. Read the result, for example "Cleaned <plugin>: undeleted + disabled N record(s)". It also reports any records it skipped because it could not decode them, or refused because they are injected or incomplete.
4. Save the plugin.

For other deleted records FO4IDE clears the deleted flag, sets Initially Disabled, and zeroes the data.

## Clean unused masters

Choose **Clean masters**. FO4IDE runs a dry run first ("would remove unused master(s)"), then asks you to confirm with **Clean Masters**. Save the plugin afterwards to write the change.

## Check what you did

Run [Check for errors](/guides/check-for-errors/) on the plugin afterwards. **LOOT cleaning report** produces a YAML summary with `crc`, `itm`, `udr` and `nav` counts. It needs a plugin with no pending changes.

From a command line, Radicle's `fo4inspect` can list the same problems without changing anything: `fo4inspect itm Fallout4.esm MyMod.esp` and `fo4inspect udr MyMod.esp`.

## About automatic cleaning

FO4IDE does not have a one-click "auto clean" that runs these steps for you. We looked for one in the code and did not find it, so this guide does not describe one.

## Cleaning saves

Saves are cleaned in a different tool. See [Cleaning saves](/guides/save-cleaner/).
