---
title: "Cleaning saves"
description: "Inspect a Fallout 4 .fos save, preview a clean, and write a cleaned save with a backup."
section: "Plugins"
order: 38
---

The Save Cleaner works on Fallout 4 `.fos` files. It is in the Tool Hub under Diagnostics. The panel is titled **Save Cleaner & Editor**.

## Analyze a save

1. Open **Save Cleaner**.
2. Click **Choose Save File (.fos)**, or paste a path into the box and press <kbd>Enter</kbd>, or click **Open .fos...**.
3. Click **Analyze**.

The analysis looks at Papyrus string table use, missing MO2 plugins, active VM threads and globals.

## Choose what to clean

Under **Safe cleaner controls** switch on what you want:

- **Clean Unattached Instances**
- **Clean Undefined Elements**
- **Purge Orphan ChangeForms**

In the Threads tab each thread has a **Terminate Thread** button. Terminate Thread applies immediately, with a backup, and then re-analyzes the save.

## Preview, then clean

1. Click **Preview Clean**. This is a dry run. It shows counts for Unattached, Undefined, Threads, Orphans and Globals.
2. Click **Clean & Backup (.bak)** to apply it. The summary shows the size before and after.

FO4IDE creates a backup by default, and the summary says "Backup (.bak) created". By default the cleaned file replaces the original path, so keep the backup until you have loaded the save in game.

## Not confirmed

Where exactly the `.bak` file is written and what it is named is decided inside Radicle, and we did not confirm it. Check the folder after your first clean.
