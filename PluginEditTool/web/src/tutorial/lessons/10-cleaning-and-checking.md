---
id: cleaning-and-checking
title: Cleaning and checking a plugin
summary: Remove identical-to-master records and deleted references, then check for errors.
---

A plugin can carry junk it does not need. Clean it before you share it.

## ITM and UDR

- **ITM** means identical to master. It is an override that changes nothing. It only adds size and can hide a real change from another plugin.
- **UDR** means undeleted and disabled reference. Some plugins delete a placed object. The game can then misbehave. The cleaning step undeletes the object and disables it.

## Clean a plugin

Right-click a record in the plugin and use the Plugin entries in the menu. The menu names the plugin it acts on.

- **Remove identical to master...** finds the ITM records. It shows a preview first. You confirm before it removes them.
- **Clean (UDR)** undeletes and disables every deleted record in the plugin.
- **Quick Auto Clean (ITM + UDR)...** does both. It asks first.
- **Clean masters** removes masters that nothing uses.

Save the plugin after each step. The edits are only in memory until you do.

[Show the Records toolbar](show:records-actions)

## Check for errors

Right-click a record and pick **Check for errors**. The tool scans the plugin. The status line says how many errors and warnings it found. Each line has the severity, the code, the FormID and a message.

Fix errors first.

A link to a reference that is not persistent shows as `non_persistent_target`. The **Make N target(s) persistent** button in the results marks every listed target Persistent in the plugin you checked, then checks again. It works on the findings the filter shows.

## Other checks

- **Scan Crash Risks** in the Records toolbar looks across every plugin for links that point at nothing.
- **Check circular leveled lists** finds lists that contain themselves.
- **Build reachable info** and **LOOT cleaning report** are in the same menu.

## Order of work

1. Check for errors.
2. Clean.
3. Check again.
4. Save.

Test the plugin in the game after you clean it.
