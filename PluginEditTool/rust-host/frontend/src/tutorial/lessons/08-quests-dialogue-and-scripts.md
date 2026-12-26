---
id: quests-dialogue-and-scripts
title: Quests, dialogue and Papyrus scripts
summary: Use the Editors for quests and dialogue, and compile a script.
---

A quest has stages, objectives and aliases. Dialogue is a set of topics and the responses an NPC gives. A scene runs actors through phases. Scripts add behaviour to all of these.

## The Editors

Open the Editors tab. It has these cards:

- **Quest** edits stages, objectives and aliases for one quest.
- **Dialogue** edits topics and responses for one quest.
- **Scene** edits the phases, actors and actions of one scene.
- **New quest from template** asks a few plain questions and gives you a quest draft. Finish it in the Quest editor.

[Show the Editors tab](show:tab-editors)

Start with **New quest from template**. It is the easiest way to get a working quest record.

## Scripts on records

A script attaches to a record through a subrecord named `VMAD`. That stands for Virtual Machine Adapter. It lists the scripts on the record, and the values of their properties. Quest stages and scene phases can also hold script fragments in the same subrecord.

If you remove a scene phase that a fragment uses, the tool refuses and tells you which fragment binds it.

## Compile a script

A script is a `.psc` source file. The game runs the compiled `.pex` file. The compiled files go in `Data\Scripts`. Sources go in `Data\Scripts\Source`.

1. Open the Papyrus tab.
2. Press **Compile**.
3. Choose the `.psc` file or a folder.
4. Press the **Compile** button at the bottom of the form.

The compiler is `PapyrusCompiler.exe`. In Settings, the Tools section has a **Papyrus Compiler** path. If it is blank, the tool looks in your Fallout 4 install.

[Show the Papyrus tab](show:tab-papyrus)

**Decompile** goes the other way. It turns a `.pex` into a `.psc` so you can read it.

## When it fails

Read the message the tool shows. A missing import is a common cause. Add the folder that holds the base game script sources to Imports.
