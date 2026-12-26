---
title: "Loading plugins and reading the load order"
description: "How FO4IDE builds your load order from an MO2 profile, and how to scan and read conflicts."
section: "Plugins"
order: 20
---

## Where the load order comes from

FO4IDE reads the active profile of your MO2 instance. It does not have its own load order.

- It needs `profiles\<profile>\plugins.txt`. Without it the load fails with `Mo2PluginsMissing`.
- It finds each plugin file the way MO2 does: the game Data folder first, then enabled mods from lowest to highest priority, then the overwrite folder.
- It reads `Fallout4.ccc` from the game folder.
- `Fallout4.esm` is always first, and only checked plugins in `plugins.txt` are loaded. A checked plugin whose file cannot be found is counted as missing.

Radicle builds the final order from these inputs. If the order has a missing master, a master that is too new, or a master cycle, the load fails with `Mo2LoadOrderInvalid` instead of guessing. Other findings appear as warnings.

## Enable and disable plugins in MO2

FO4IDE does not edit `plugins.txt`, `modlist.txt` or `ModOrganizer.ini`. Change your load order in MO2, then click **Refresh** or **Load Env** in FO4IDE. FO4IDE watches those files and tells you when what it loaded is stale.

## Browse the load order

The Records tool has a **Files** view and a **Conflicts** view of the tree. The toolbar has **Load Env**, **Open MO2**, **Scan Conflicts**, **Scan Crash Risks** and **Refresh**.

In the plugin picker each row shows the load-order index in hex, the name, and a tag: ESM, ESL or ESP.

## Scan for conflicts

1. Click **Scan Conflicts**. The result summary appears in the status bar.
2. Switch the tree to **Conflicts** to see only contested records.
3. Open a record and use its **Conflicts** tab.

The Conflicts tab can show values, flags and FormIDs separately (**All Conflicts**, **Values**, **Flags**, **FormIDs**). A card view shows the base plugin against the winner, and a matrix view shows one column per plugin. The winner is the version the game uses.

Rows carry one of these severities: No Conflict, Override, Conflict, Critical, Single Record. You can filter to conflicts, real conflicts, or critical only.

## Crash risks

**Scan Crash Risks** scans every plugin for dangling FormLinks, which point at a record that does not exist. The button's tooltip says this; this guide has not confirmed the exact format of the results.

## Next

- [Edit a record](/guides/editing-records/)
- [Write a patch for the winners](/guides/merged-patch/)
