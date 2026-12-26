---
title: "Editing ABC scripts in SWF files (Apply script)"
description: "Change the compiled ActionScript 3 of a Scaleform menu with the SWF / AS3 tool."
section: "Assets"
order: 60
---

**Apply script** is a button in the **SWF / AS3** tool. It is not a batch script runner for plugins, and FO4IDE has no feature of that name for plugin records. For plugin changes in bulk, see the Spreadsheet in [Editing records](/guides/editing-records/) or the MCP tool `batch_patch_records`.

## What it edits

Fallout 4 menus are SWF files. Their ActionScript 3 is compiled to ABC bytecode. The tool shows that bytecode as assembly text, not as ActionScript source. You need to know ABC assembly to use this safely.

## Steps

1. Open **SWF / AS3** and open an SWF.
2. In the **Scripts (ABC)** list on the left, pick a method that has a body. With more than one ABC block, a **Block** dropdown appears. A file with no ABC shows "No ABC scripts in this SWF."
3. The right side shows the method's disassembly in a text area labelled **ABC script**, and an instructions view.
4. Edit the text. **Apply script** and **Revert** turn on when you change it.
5. Click **Apply script**. If the text is invalid, the refusal message appears. Otherwise the page refreshes with your change.
6. **Revert** restores the loaded text. There is no separate preview.

## Not confirmed

Apply script changes the SWF in memory. We did not confirm how or whether FO4IDE then writes the SWF to disk, so check the tool's save options and keep a copy of the original.
