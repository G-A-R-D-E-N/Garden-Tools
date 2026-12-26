## What is a master?

A master is a plugin that another plugin depends on. Every plugin lists its masters in its header, and the game loads those masters first. If a master is missing, the records that point at it break and the game can crash. Use the Records tab to see which masters a plugin has. To drop masters a plugin no longer uses, right-click one of its records, then in the Plugin section choose Clean masters. To add one, choose Add masters.

## How does load order work?

Plugins load from the top of the list to the bottom. When two plugins change the same record, the one that loads later wins; the earlier ones are overridden. A plugin always has to load after its masters. FO4IDE shows every plugin that touches a record side by side in the Records tab conflict matrix, so you can see who wins and who is overridden.

## What are FormIDs and FormKeys?

A FormID is an eight digit hex number that identifies a record. The first two digits are the load-order slot of the plugin that created it, and the last six are the record's own ID (its ObjectID). Because the slot changes whenever your load order changes, FO4IDE also shows a FormKey: the six digit ObjectID plus the plugin name, like 000ABC:Fallout4.esm. A FormKey stays the same wherever the plugin sits in your load order. To change a record's ID, right-click it and choose Change FormID. Press Ctrl+K and type a FormID or an editor ID to find a record.

## What is the ESL flag and what are light plugins?

An ESL (light) plugin has the ESL flag set in its file header, or uses the .esl extension. Light plugins do not use up a normal load-order slot, so they let you go past the plugin limit. The catch is that every new record in a light plugin must have an ObjectID of 0xFFF or lower, so only 4096 different IDs are available. A plugin with a larger ObjectID cannot be saved with the light flag. To make a plugin fit, right-click one of its records and choose Compact to ESL in the Plugin section. It renumbers every record's FormID into the 0x800-0xFFF range, which can break references from other plugins that depend on it.

## What are ITM records and how do I clean them?

ITM stands for Identical To Master. It is an override record that copies a master's record without changing anything. It does nothing useful, but it can accidentally undo another mod's change that loads between the master and your plugin. In FO4IDE, right-click a record, then in the Plugin section choose Remove identical to master. It shows you a preview of what it will remove before it changes anything. Save the plugin afterwards.

## What are UDR records and how do I clean them?

UDR is short for Undelete and Disable References, the standard cleaning step for deleted references. Some mods mark world references as deleted, which can cause crashes. The cleaning fix is to undelete each deleted reference and mark it initially disabled, so it still does nothing but no longer counts as deleted. In FO4IDE choose Clean (UDR) in the Plugin section of the record right-click menu. Quick Auto Clean (ITM + UDR) does both cleanings in one step. Deleted navmeshes cannot be undeleted this way. Always keep a backup of the plugin first, and do not clean the game's own master files.

## Do I need to save my changes?

Yes. Edits are kept in memory until you save. Changing a field marks the plugin as changed. Right-click a record and choose Save with the plugin name, or use Save Changes in the Spreadsheet, to write the plugin to disk. Close the game before saving over a plugin it is using.

## What is a BA2 archive?

BA2 is Fallout 4's archive format, the one that holds meshes, textures, sounds and scripts so a mod ships as a few big files instead of thousands of loose ones. There are two kinds: General archives for most files, and Texture archives (DDS) for textures. By convention a plugin's archives are named after it, such as MyMod - Main.ba2 and MyMod - Textures.ba2. Loose files in the Data folder override files inside an archive. Use the Archives tab to search, preview and extract files from BA2 and BSA archives. Use Export Mod to pack your tracked edits into a Main and a Textures BA2 named after your mod, or into loose files; FO4IDE writes the BA2 files itself.

## What are previs and precombined meshes, and why did my edit break them?

Fallout 4 merges the static objects in a cell into precombined meshes and stores visibility data (previs) so the game can draw big areas quickly. That data only matches the exact objects it was made from. If a plugin moves, deletes, disables or otherwise changes one of those objects, the precombined mesh for that area is no longer valid, and you can see missing or doubled objects and lower frame rates. Open the Previs tab to audit broken precombined geometry and previsibines across your load order. To avoid breaking it, do not edit static references in cells that already have precombined data unless you also redo the previs for the cell.

## What is Papyrus and how do I write a script?

Papyrus is Fallout 4's scripting language. You write source as a .psc text file, and the Papyrus compiler turns it into a .pex file that the game runs. A script is attached to a record, such as a quest, a reference or a magic effect. A tiny script looks like this:

```
Scriptname MyActivator extends ObjectReference

Event OnActivate(ObjectReference akActionRef)
    Debug.Notification("Hello from FO4IDE")
EndEvent
```

Open the Papyrus tab to compile, decompile, type-check and browse scripts. It needs PapyrusCompiler.exe, which FO4IDE finds in your Fallout 4 install, or which you can set in Settings under External Tools. Ctrl+S saves the script you are editing. The Blueprint tab builds scripts from a visual node graph that compiles to Papyrus.

## How do I load my game or my mod list?

Click Load Game / Mods and pick either your Mod Organizer 2 instance folder (the one that contains mods and profiles) or your Fallout 4 game or Data folder. FO4IDE remembers your choice for next time.

## Which tab does what?

Records browses plugins, edits records and shows the conflict matrix. Cell Viewer shows interior and exterior cells in 3D. NIF 3D inspects meshes, materials, collision and UVs. SWF / AS3 edits Scaleform interface files. Blueprint builds Papyrus scripts as node graphs. Papyrus compiles and browses scripts. Archives searches BA2 and BSA files. Export Mod reviews your edits and packs them. Save Cleaner inspects savegames and removes orphaned script instances. Audio converts WAV, xWMA and FUZ voice files. Animation previews Havok HKX skeletons and clips. LODGen plans LOD bakes. Editors authors quests, dialogue and scenes. Apply Script runs a script over many records, starting in a dry run. Localization edits STRINGS, DLSTRINGS and ILSTRINGS tables. Previs audits precombined geometry. Debug Tools and Debug Checks are diagnostics.

## How do I change lots of records at once?

Use Apply Script in Records & Data. It runs a JavaScript script over the records of the plugins you choose. It starts in Dry run, where writes are only logged, so you can check the result before anything changes. Stop ends it at once. Real writes stay in memory until you save the plugin.

## Where do I set my API key for AI answers?

Open Settings and go to AI Provider. Pick Claude (Anthropic API), Gemini or Ollama and add your key or model there. The key is stored by the FO4IDE host and is never sent to the page. Without a key the helper still answers from the built-in help and lessons.

## Where is the log and how do I report a bug?

The log file is at %APPDATA%\FO4RecordEditor\logs\FO4IDE.log on Windows. Open Help for the bug report link and attach that file.
