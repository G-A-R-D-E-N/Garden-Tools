---
id: weapon-variant-and-omods
title: A weapon variant and its mods
summary: Copy a weapon, change it, and see how OMODs and crafting recipes fit in.
---

This lesson makes a copy of a weapon with a different damage value. You will meet the three record types that make up weapon mods.

## The three records

- `WEAP` is the weapon itself. It has an Object Template. The template lists the mod combinations the weapon can use.
- `OMOD` is one mod, such as a short barrel. It has a Form Type, an Attach Point, Includes and Properties.
- `COBJ` is the recipe that lets you build a mod at a workbench. Its created object (CNAM) points at the mod.

For example, in `Fallout4.esm` the recipe `co_mod_10mm_Barrel_Short` creates the mod `mod_10mm_Barrel_Short`.

## Copy a weapon

1. Search for `10mm` and open the `WEAP` record.
2. Right-click a value and pick **Copy as new record into...**.
3. Choose your plugin, or `<new file.esp>` for a new one.
4. Press **Duplicate**.
5. Give the copy its own EditorID, such as `MyPistol`.

A new record gets a new FormID in your plugin. It does not touch the original.

## Change a field

Open your copy. Find the damage in the weapon data. The field is called Damage - Base. Right-click the value in your plugin's column and pick **Edit value**. The shortcut is `F2`. Type a new number and confirm it.

If you want to change the original weapon instead, use **Copy as override into...**. Then the game uses your value for that weapon whenever your plugin loads.

## Add a mod

Copy an existing `OMOD` the same way. Open the copy and change its Properties. Each property says which weapon value it changes and by how much. Then copy the matching `COBJ` and point its created object at your new `OMOD`.

## Save

Press **Save Plugin** or use the Save entry in the right-click menu. Edits are only in memory until you do.

[Show the search box](show:records-search)
