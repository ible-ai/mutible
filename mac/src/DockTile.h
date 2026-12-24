// DockTile.h — Objective-C, no code. What the Dock tile plug-in
// (mac/dockplugin/MutibleDockTile.mm, in Contents/PlugIns) and the app
// agree on, besides the items themselves (src/DockItems.h).
//
// The plug-in shows the Dock icon's items while mutible is not running
// (macOS asks only a running app for applicationDockMenu:). A pick launches
// the plug-in's own app bundle with `--dock-item <id>` (DockItems::kArgument),
// which AppDelegate's applicationDidFinishLaunching: reads. Should that copy
// already be running when the item is picked (it started while the menu was
// open), the plug-in posts MCDockItemNotification instead, whose object is
// the app bundle's path and whose userInfo's MCDockItemKey is the id; a
// running mutible takes it only when the path is its own bundle's, so a
// second copy (a build beside the Homebrew one) never answers for another.
#pragma once

#define MCDockItemNotification @"ai.ible.mutible.dock-item"
#define MCDockItemKey @"item"
