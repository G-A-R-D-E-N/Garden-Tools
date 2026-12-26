---
id: how-fo4-loads-data
title: How Fallout 4 loads data
summary: Masters, plugins, load order and archives, and why the last plugin wins.
---

Fallout 4 builds its world from many files in the `Data` folder. This lesson explains the parts. You need them for every later lesson.

## Plugins and masters

A plugin is a file that ends in `.esm`, `.esp` or `.esl`. It holds records. A record is one thing in the game, such as a weapon, a quest or a placed object.

`Fallout4.esm` is the base game. Every other plugin builds on it. A plugin lists the plugins it depends on. Those are its masters. The game loads the masters first.

Three header flags matter:

- **ESM** marks a master file.
- **ESL** marks a light plugin. It uses a small slice of the FormID space.
- **Localized** moves text into string tables. `Fallout4.esm` has this flag.

A plugin with the ESM flag loads before plugins without it. The file ending does not decide this. The flag does.

## Load order

The load order is a list. The game loads plugins from the top of the list to the bottom. Mod managers write the list to `Plugins.txt`. A line that starts with `*` is an active plugin.

The official plugins come first. Creation Club content comes next. Then come the plugins with the ESM flag, and then the rest in list order.

## The last plugin wins

Two plugins can change the same record. The plugin that loads later wins. The earlier change is still in its file, but the game ignores it.

This is why load order matters. It is also why you can change a game record without touching the game files. You write an override into your own plugin.

## Archives and loose files

Meshes, textures, sounds and scripts can live in BA2 archives. A mod often ships `<Plugin> - Main.ba2` for general files and `<Plugin> - Textures.ba2` for textures. A loose file in the `Data` folder wins over the same path inside an archive.

Scripts are `.pex` files in `Data\Scripts`. Their sources are `.psc` files in `Data\Scripts\Source`.

## Try it

Open the Tools menu. Every tool opens as a tab. Then load your game from the Records toolbar.

[Show the Tools menu](show:tools-menu)

[Show the Records toolbar](show:records-actions)

Click **Load Game / Mods** and pick your Mod Organizer 2 folder or your Fallout 4 `Data` folder. If the tool picks the wrong folder, open Settings. The Game section has the Fallout 4 Folder, the Data Folder and the MO2 Instance.

[Show Settings](show:settings)
