---
id: leveled-lists
title: Leveled lists
summary: Add your item to loot lists without replacing the whole list.
---

A leveled list picks one item from a list when the game needs it. Containers, enemies and vendors use them to decide what to hold.

## The record

`LVLI` is a leveled item list. These fields matter:

- **Chance None** is the chance, in percent, that the list gives nothing.
- **Flags** change how the list picks. The two common ones are *Calculate from all levels <= player's level* and *Calculate for each item in count*. *Use All* gives every entry instead of one.
- Each entry has a **Level**, an **Item**, a **Count** and a **Chance None** of its own.

An entry only counts when the player's level is at least its Level.

For example, `LL_Ammo_Fatman` in `Fallout4.esm` is a list of Fat Man ammo.

## Add an entry

You add an entry in your own plugin. The list stays in the base game.

1. Open the `LVLI` record.
2. Right-click a value and pick **Copy as override into...**.
3. Choose your plugin.
4. Open the Entries list in your plugin's column. Use the right-click menu to add an entry. If the menu offers one template, it says **Add**. If it offers several, it lists them.
5. Fill in the Level, the Item and the Count.
6. Save the plugin.

## The wrapper trick

Two mods that both override the same list will conflict. The last one wins and the other mod's entry is lost.

The **Copy as wrapper into...** action is another way. It copies the list into your plugin as a new record. Then it overrides the original in your plugin as a list with one entry, which is the copy.

The action asks for an EditorID for the copy. It must differ from the original's.

## Check for loops

A list that contains itself never ends. Right-click and pick **Check circular leveled lists** to scan a plugin.

[Show the search box](show:records-search)
