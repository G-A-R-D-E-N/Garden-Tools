---
id: records-and-formids
title: Records, FormIDs and EditorIDs
summary: How to read a record name, a FormID and a load-order index.
---

Every thing in the game is a record. Each record has a type, a FormID and usually an EditorID.

## Record types

The type is four letters. You will meet these often:

| Type | What it is |
|---|---|
| `WEAP` | A weapon |
| `OMOD` | A weapon or armor modification |
| `COBJ` | A crafting recipe |
| `LVLI` | A leveled item list |
| `QUST` | A quest |

## FormIDs

A FormID is eight hex digits. The first two digits are the load-order index. The last six digits are the object ID.

For example, the 10mm pistol in `Fallout4.esm` is `00004822`. The `00` says the record comes from the first plugin. The `004822` is the object ID.

The index depends on the load order. A record can have a different first byte on another setup. This tool shows a record as the six digits, a colon and the plugin name, for example `004822:Fallout4.esm`. That form does not change when the load order changes.

Inside a plugin file the first byte is a position in that plugin's master list. The masters come first and the plugin itself comes last. A record that `DLCRobot.esm` adds has index `01`, because `Fallout4.esm` is its only master.

## Light plugin FormIDs

A light plugin uses FormIDs that start with `FE`. The next three digits are the light slot and the last three digits are the object ID. A light plugin can only use object IDs from `0x800` to `0xFFF`. That is why a light plugin holds at most 2048 new records.

The game allows up to 254 full plugins and 4096 light plugins at once.

## EditorIDs

An EditorID is a readable name, such as `10mm`. Mods use it to find records. The game does not need it. Two plugins can use the same EditorID for different records, so use the FormID when you must be exact.

## Try it

Open the Records tab. Use the tree mode switch to choose Files. The tree then shows the load order plugin by plugin.

[Show the tree mode switch](show:records-tree-mode)

Type `10mm` into the search box. Results appear under RECORDS. Click one to open it.

[Show the search box](show:records-search)
