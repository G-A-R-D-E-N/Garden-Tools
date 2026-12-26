---
title: "Editing records"
description: "Change a field, save the plugin, and understand what FO4IDE will and will not let you write."
section: "Plugins"
order: 30
---

## Edit a field

1. Load your profile ([Getting started](/guides/getting-started/)).
2. Pick a record in the Records browser, or press <kbd>Ctrl</kbd>+<kbd>K</kbd> to search by name, field or FormID.
3. Select a field and press <kbd>F2</kbd>, or right-click and choose **Edit value**.
4. Press <kbd>Enter</kbd> to commit or <kbd>Escape</kbd> to cancel. Booleans and enums use a dropdown, and reference fields use a record picker.

The status text says "Saving..." while you commit, but this only changes the plugin in memory. Nothing is written to disk yet.

## Save to disk

Right-click a record and choose **Save "<plugin name>"**. In the Spreadsheet tool use **Save Changes (N)**.

Saving writes the plugin the edit belongs to, in place. The write is atomic, and FO4IDE first checks that the file on disk still matches what it loaded. If another program changed it, you get `PluginChangedOnDisk` and nothing is overwritten.

There is no undo in the Records grid. To throw away unsaved edits, reload with **Load Env** and choose **Discard and reload**. The Quest, Dialogue and Scene editors do have <kbd>Ctrl</kbd>+<kbd>Z</kbd> and <kbd>Ctrl</kbd>+<kbd>Y</kbd>.

## Read-only plugins

You cannot write official game plugins, DLC, plugins named `cc*`, or anything inside the game Data folder. A read-only record shows a notice with **Copy as override into patch**. Copy the record into your own plugin first, then edit the copy.

Some fields are read-only for a reason the grid states, for example:

- Localized string: the text lives in the string tables.
- Derived count: it follows the number of list entries.
- Opaque value: it could not be decoded into an editable form.

## Copy a record into a plugin

In the record context menu you will find **Copy as override into...**, **Copy as new record into...**, **Deep copy as override into...** and, for leveled lists, **Copy as wrapper into...**.

The target dialog lists loaded plugins and lets you create a new `.esp` or `.esl`. The default new name is `ConflictPatch`. FO4IDE warns you when the copy would not win (**Override will not win**) or when the record already exists in the target.

New plugins are created in `<MO2 mods>\FO4IDE New Plugins` by default. Enable the new plugin in MO2 and place it last.

## FormIDs

FO4IDE shows a FormKey such as `000800:MyMod.esp`: six hex digits, a colon, and the plugin that owns the record. To renumber, use **Change FormID...** and enter up to six hex digits.

**Compact to ESL** renumbers every record into the light range `0x800` to `0xFFF` and can break references from other plugins. FO4IDE asks you to confirm.

## Bulk edits

The **Spreadsheet** tool edits records of one type in a table. Choose a plugin and a record type, click **Load**, edit cells, then **Save Changes (N)**. It loads 200 rows per page and asks before discarding unsaved cell edits.

## Not confirmed

Whether a saved plugin keeps untouched records byte for byte is Radicle's job. Radicle states that it preserves data it did not change, but this guide did not verify that end to end.
