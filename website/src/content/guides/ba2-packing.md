---
title: "Packing and unpacking BA2 archives"
description: "List, extract, compare and pack BA2 archives with the Archive panel."
section: "Assets"
order: 50
---

The **Archives** tool is in the Tool Hub under Assets & Audio. It can list, extract, compare and pack BA2 archives.

## What it supports

Reading uses Radicle and covers general archives (`BTDX/GNRL`) and texture archives (`BTDX/DX10`) at versions 1, 7 and 8. Other versions are rejected with an explicit error. The file picker also accepts `.bsa`, but Radicle does not read BSA files, so treat BSA as unsupported.

## List and extract

1. Type a path into the path box or click **Browse...**, then click **List**.
2. Narrow the list with the filter. The mode can be **Contains**, **Wildcard** or **Regex**. The list shows up to 2000 entries.
3. Tick entries and click **Extract Selected (n)**, or click **Extract All**. With a filter set, Extract All takes only the matching files.
4. Choose a folder. Tick **Overwrite existing files** only if you want that. After a success an **Open folder** button appears.

If you change the archive or the filter after listing, FO4IDE asks you to list again before extracting. Extraction refuses absolute paths, `..` segments, and names that would collide on a case-insensitive disk. Texture entries come out with a rebuilt DDS header when the stored data lacks one.

Extracting into the Fallout 4 Data folder is refused while the game or the Creation Kit is running.

## Compare two archives

Open **Compare with another archive**, pick archive B, and click **Compare**. The result shows added, removed, changed and identical counts, and lists the first 200 paths in each group. Files are matched by path without regard to case, then compared by size and by their decompressed content.

## Pack a folder

Open **Pack folder(s) into a new BA2**.

1. **Src:** click **Add folder...** for each folder to pack.
2. **Out:** choose the output file. FO4IDE adds `.ba2` if you leave it off.
3. **Root:** choose the folder that paths inside the archive are relative to, usually your mod's `Data` folder.
4. **Fmt:** pick **General** for meshes, sounds and scripts, or **DDS (textures only)** for textures.
5. Leave **Compress** ticked unless you need uncompressed data, then click **Pack**.

The Pack button stays disabled until you set a source, an output and a root. A source path may not contain a comma.

### Packing needs Archive2

Packing runs Bethesda's `Archive2.exe`, which comes with the Creation Kit. FO4IDE does not ship it and does not pack with Radicle. FO4IDE looks for it in the `ARCHIVE2_PATH` environment variable, the `Archive2Path` setting, the Fallout 4 `Tools\Archive2` folder, and your `PATH`. Without it you get the error "Archive2.exe is not configured".

FO4IDE writes to a temporary file next to your output and moves it into place when Archive2 succeeds.

### Names

FO4IDE enforces no archive naming rule. Vanilla archives follow `<Plugin> - Main.ba2` and `<Plugin> - Textures.ba2`, and a plugin loads archives that share its name. This guide has not confirmed the full naming rules the game applies, so test your archive in game.

### What we did not confirm

How Archive2 lays out DX10 textures and orders entries is Archive2's behaviour, and we did not check it. FO4IDE does not check that texture sources are `.dds` files.

## With MCP

The same operations exist as the tools `archive_list`, `archive_compare`, `archive_extract_file`, `archive_extract_selected`, `archive_extract_all` and `archive_pack`. See [MCP automation](/guides/mcp-automation/).
