---
id: assets-and-ba2
title: Assets and BA2 archives
summary: Browse archives, extract files and pack your own BA2.
---

Meshes, textures and sounds are assets. A BA2 is an archive that holds many assets in one file.

## Two kinds of BA2

A general archive holds meshes, sounds, scripts and other files. A texture archive holds textures. Mods usually ship both. The names are `<Plugin> - Main.ba2` and `<Plugin> - Textures.ba2`. For example `DLCRobot - Main.ba2` and `DLCRobot - Textures.ba2`.

## Browse an archive

Open the Archives tab.

[Show the Archives tab](show:tab-archive)

1. Press **Browse...** and pick a `.ba2` file.
2. The list shows the files in it. Use the filter box. The modes are Contains, Wildcard and Regex.
3. Select files and press **Extract Selected**, or press **Extract All**.

To see how two archives differ, open **Compare with another archive**.

## Pack a folder

Use this to ship your own meshes and textures.

1. Make a folder that matches the game's layout. A mesh goes in `Meshes\...`, a texture in `Textures\...`.
2. In the Archives tab, open **Pack folder(s) into a new BA2**.
3. Use **Add folder...** to add your folder.
4. Set **Out** to the path of the new `.ba2` file. **Save...** opens a file picker.
5. Set **Root** to the folder that the paths inside the archive are relative to. Use your mod's `Data` folder.
6. Set **Fmt**. Use General for meshes, sounds and scripts. Use DDS for textures only. Tick **Compress** if you want a smaller file.
7. Press **Pack**.

If the root is wrong, the paths inside the archive are wrong. The game then cannot find your files.

## Loose files or archive

Loose files are easy to test. You can change them and play. An archive is one file and loads fast. A loose file wins over the same path in an archive.

The Export Mod tool can write either form. Lesson 11 covers it.
