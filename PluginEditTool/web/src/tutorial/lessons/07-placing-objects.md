---
id: placing-objects
title: Placing objects in a cell
summary: Open a cell, pick a patch plugin and drop objects into it.
---

A cell is one place in the world, such as a room or a square of the map. A placed object in a cell is a reference. Your plugin stores the references you add.

## Open the Cell Viewer

Open the Cell Viewer tab. It shows a 3D view of a cell.

[Show the Cell Viewer tab](show:tab-cell)

1. Press **Browser** to show the Cell Browser on the left.
2. Search for a worldspace or a cell. You must load your game first.
3. Pick a cell and load it.

## Make, copy and rename cells

Right-click a cell in the Cell Browser to see these choices:

- **New interior cell…** makes an empty interior cell. You can also right-click an empty part of the list.
- **Duplicate cell…** copies an interior cell and every reference in it under new FormIDs. Navmeshes are not copied.
- **Rename cell…** changes the editor ID. A cell from another plugin is copied into your plugin first.
- **Delete cell…** removes a cell your plugin created, with every reference, navmesh and landscape record in it. It is refused while anything outside the cell still points at it, and for a worldspace's persistent cell.
- **New worldspace…** makes an empty worldspace. The viewer then switches to grid mode with the new worldspace filled in, so **Create exterior CELL** adds its first cell.

Each choice except Delete asks for an editor ID and the plugin to write to. Delete asks you to confirm first.

## Choose a patch plugin

You never edit the cell in the base game. You write your changes into a patch plugin. The bar at the top of the Cell Viewer shows the **Patch plugin**.

Press **Choose** and pick a plugin. The list also offers `<new file.esp>` for a new one. Press **Change** to pick another one later.

You cannot place anything until a patch plugin is chosen. If you have not chosen one, your first edit asks for it. The question is called **Save cell edits into**.

## Place an object

1. Press **Objects** to show the Placeable Objects drawer.
2. Find the object you want.
3. Drag it onto the 3D view and drop it.

The object is created in your patch plugin. It snaps to the grid if snapping is on.

## Move, copy and remove

- `Ctrl+D` duplicates the selected reference.
- `Ctrl+C` copies the selected references. Load another cell, or stay in this one, and press `Ctrl+V` to paste the copies under the mouse pointer, or at the centre of the view when the pointer is outside it. `Ctrl+Shift+V` pastes them at the same coordinates, which suits interiors built on the same layout. A paste is one undo step, and each copy gets a new FormID in your patch plugin.
- `Delete` deletes it.
- `Ctrl+Z` undoes an edit. `Ctrl+Y` redoes it.

## Saving

Each edit is written to the patch plugin right away. You do not need a separate save step. The log in the Cell Viewer shows a line for each edit.

If something does not drop, check the log. It says why, for example that no cell is loaded or that another edit is still running.
