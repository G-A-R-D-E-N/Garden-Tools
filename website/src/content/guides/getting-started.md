---
title: "Getting started with FO4IDE"
description: "Install FO4IDE, open it, and load your Mod Organizer 2 profile."
section: "Start here"
order: 10
---

FO4IDE is one program that edits Fallout 4 plugins and also acts as an MCP server. This guide gets it running and loads your mods.

## What you need

- Windows 10 or 11, 64-bit.
- The Microsoft Edge WebView2 Runtime (x64). Most current Windows installs already have it.
- The Microsoft Visual C++ 2015-2022 Redistributable (x64). If FO4IDE shows no window and prints nothing, this is the usual cause.
- Your own copy of Fallout 4. FO4IDE ships no game files and reads the ones you have.
- Mod Organizer 2 if you want to edit a plugin that overrides mods.

No .NET runtime is needed. Linux has a separate [install guide](/guides/linux-install/).

## Install

1. Download the FO4IDE zip from the [releases page](https://github.com/G-A-R-D-E-N/Garden-Tools/releases).
2. Unzip it anywhere and keep the folder together. The program loads `web\dist\` and `radicle.dll` from beside itself.
3. Run `FO4RecordEditor.exe`. The executable keeps its old name so existing MO2 entries and MCP configs keep working.

## Run it through Mod Organizer 2

If the plugin you are editing overrides other mods, start FO4IDE from MO2:

1. In MO2 choose **Settings**, then **Executables**, then **Add from file**.
2. Pick `FO4RecordEditor.exe` and launch it from MO2.

## Load your load order

On the Home hub you will find three buttons: **Load Environment**, **Open MO2** and **Browse Records**.

1. Click **Open MO2**.
2. In the folder dialog, select your MO2 instance folder. It must contain a `profiles` folder.
3. FO4IDE reads the active profile and loads its plugins. The Home hub then shows `MO2: <profile name>`.

FO4IDE remembers the instance. Next time, **Load Environment** (called **Load Env** on the Records toolbar) reloads it. If you have edits that are not saved, FO4IDE asks before it discards them: **Discard pending edits?**

Opening the Records tool without a loaded profile shows: No plugins loaded. Click "Load Env" or "Open MO2".

## Settings

Open **Settings** from the top bar. **Auto-Detect All** looks for your Fallout 4 folder and tool locations. The fields you will use most:

| Field | What it does |
| --- | --- |
| Fallout 4 Folder | Leave blank to auto-detect. |
| Data Folder | Overrides what Load Env uses. Blank auto-detects. |
| MO2 Instance | The folder with `mods` and `profiles`. Open MO2 fills it in. |
| New Plugin Folder | Where new plugins are written. Blank uses the MO2 mods folder. |

Settings are stored in `%APPDATA%\FO4RecordEditor\settings.json`, and the log is `logs\FO4IDE.log` in that folder.

## Where edits go

Edits stay in memory until you save the plugin. Official game plugins, DLC and `cc*` plugins cannot be written. New plugins are created in `<MO2 mods>\FO4IDE New Plugins` unless you set **New Plugin Folder**. See [Editing records](/guides/editing-records/).

## Not covered yet

Loading a plain Data folder without MO2 is shown in the interface as "Standalone Game Data", but this guide does not describe a way to trigger it because we could not confirm one in the code. Use MO2 for now.
