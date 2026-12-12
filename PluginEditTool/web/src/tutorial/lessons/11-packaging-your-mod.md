---
id: packaging-your-mod
title: Packaging your mod
summary: Export your plugin and assets as BA2 archives or loose files.
---

When your mod works, you package it. The Export Mod tool collects your changes in one step.

[Show the Export Mod tab](show:tab-mod-export)

## What it does

The Export Mod tab lists **Tracked Mod Changes**. These are the plugins you edited and the files you added. You can add more files with **Add file...** and **Add folder...**.

Each row has a state. **Unsaved** means the plugin has edits that are not on disk. **Needs compile** means a script changed. **Ready** means the row is ready to export.

## Set it up

1. Type a **Mod name**.
2. Pick an **Output folder**.
3. Choose a **Package format**.
   - **BA2 Archives** writes `Main.ba2` and `Textures.ba2`. You do not need `Archive2.exe`.
   - **Loose Files** writes the standard `Data` folder layout. Mod Organizer 2 and Vortex read it.
4. Set the options:
   - **Compress BA2 archives (zlib)** makes smaller archives.
   - **Save unsaved plugins before export** writes your plugins first.
   - **Compile modified .psc Papyrus scripts before export** builds changed scripts.
   - **Include .psc sources in the export** adds the source files.
   - **Overwrite existing files in output folder** replaces old output.
5. Press **Compile & Export Mod**.

When it finishes, the tool shows a report with the mod name and the format.

## Test before you share

Install the output with your mod manager. Start the game and test it. Check that:

- The plugin is in the load order and active.
- Its masters are active and load before it.
- Your scripts, meshes and textures work.

## Share it

Zip the output folder. Put a short description with it. Say which masters and which game version it needs. The site you upload to has its own rules, so read them first.
