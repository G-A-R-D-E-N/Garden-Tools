---
id: overrides-and-conflicts
title: Overrides and conflicts
summary: See which plugin wins, and what the colours in this tool mean.
---

An override is a copy of a record in a later plugin. It replaces the earlier record. A conflict is when two plugins change the same field in different ways.

## Why conflicts happen

Plugin A and plugin B both change the same weapon. B loads later. The game uses B's value for each field they disagree on. A's change is lost for that field.

Most overrides are fine. A conflict is a problem only if the loser should have won.

## Find them

Open the Records tab. Use the tree mode switch to choose Conflicts. The tree then lists records that more than one plugin touches.

[Show the tree mode switch](show:records-tree-mode)

**Scan Conflicts** checks the whole load order. **Scan Crash Risks** looks for links that point at records that do not exist.

[Show the Records toolbar](show:records-actions)

## Read a record

Open a record. It shows one column per plugin that has the record. Each row is one field.

Each plugin's cell has a state:

- **Not defined**: this plugin does not set the field.
- **Master**: the first definition.
- **Identical to master**: an override that changes nothing.
- **Single record**: only one plugin has it.
- **Override without conflict**: it changes the field and nothing disagrees.
- **Conflict winner (what the game uses)**: shown in bold with an amber tint.
- **Conflict loser**: shown in red with a line through it.

The row tint shows how serious the field is. The levels are No conflict, Benign conflict, Override without conflict, Conflict and Critical conflict. Look at the red rows first.

Click **Legend** in the record view for the full list.

## Fix a conflict

You have two choices.

1. Move the plugins in your mod manager so the right one loads last.
2. Write a patch. Right-click the winning value, pick **Copy as override into...** and choose a new plugin that loads last. Then edit the field there.

A patch is the safe choice. It does not change anyone else's files.
