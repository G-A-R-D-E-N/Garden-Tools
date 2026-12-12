---
id: your-first-plugin
title: Your first plugin and its masters
summary: Make a new plugin, add the masters it needs and save it.
---

A plugin that changes the game needs a place to live. This lesson makes one and sets up its masters.

## Edits stay in memory

When you change a field, the plugin is marked as changed. Nothing is on disk yet. Save the plugin to write the file. The right-click menu has a Save entry for each plugin, and the File Header has **Save Plugin**. If you close the tool first, you lose the edit.

## Make a new plugin

The simplest way is to make the plugin when an action asks where to write.

1. Open a record in the Records tab.
2. Right-click a value in the record view.
3. Pick **Copy as override into...**.
4. A list of plugins opens. At the top are two rows: `<new file.esp>` for a full plugin and `<new file.esl>` for a light plugin.
5. Pick one and type a name in the **New plugin name** box. The suggestion is `ConflictPatch`.
6. Press **Copy**.

[Show the Records toolbar](show:records-actions)

Choose a light plugin only when the plugin will stay small. A light plugin can hold FormIDs from `0x800` to `0xFFF`.

## Masters

A master is a plugin yours depends on. If a record in your plugin points at `Fallout4.esm`, that file must be a master. If it is not, the game cannot find the record.

To see the masters, open the plugin in the tree. Click **File Header**. The tool shows a table with the number, the master name, its size and whether the plugin still uses it.

- **Sort masters** puts the masters in load-order order.
- **Clean Masters** previews the masters nothing refers to. **Remove them** deletes those masters.
- The **Light plugin (ESL)** box sets the light flag.
- **Save Plugin** writes the changes.

To add a master by hand, right-click a record and pick **Add masters...**.

## Check yourself

Open the File Header of your plugin. Every plugin your records point at must be in the list. If one is missing, add it with **Add masters...**. Then press **Save Plugin**.
