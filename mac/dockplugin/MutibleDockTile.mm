// MutibleDockTile.mm — Objective-C++. The Dock tile plug-in
// (Contents/PlugIns/MutibleDockTile.docktileplugin, named by Info.plist's
// NSDockTilePlugIn): the Dock icon's own items while mutible is not running.
//
// macOS asks only a running app for applicationDockMenu:, so before this
// (1.6.47) a right click on a mutible that was not running showed only the
// Dock's own items and the recent folders. The Dock loads this bundle in a
// process of its own (com.apple.dock.external.extra, not sandboxed) at login
// or when the icon is added to the Dock, and asks its principal class for
// -dockMenu each time the menu opens; the Dock puts that menu in front of
// its own items, which already list the recent folders (NSDocumentController's
// recents, RecentFolders.h), so they are not repeated here.
//
// The items are DockItems::kItems, the list the running app's MCDockMenu
// reads too. Picking one launches the app bundle this plug-in sits in
// (found from the plug-in's own path, never by bundle id, so a build's
// plug-in launches that build) with `--dock-item <id>`, by NSWorkspace,
// which passes launch arguments to a new instance; AppDelegate opens that
// item's window in place of what window.on-launch says. Should that copy be
// running by then, the id goes to it as a distributed notification
// (DockTile.h). While it is running the menu is the app's, so -dockMenu
// returns nil then: the items never show twice.
//
// Kept tiny: AppKit and DockItems.h only, none of the app's code.
#import <Cocoa/Cocoa.h>

#import "DockTile.h"
#include "DockItems.h"

@interface MutibleDockTilePlugIn : NSObject <NSDockTilePlugIn>
// The menu stays alive while the Dock shows it (NSDockTile.h: an
// autoreleased menu drops its picks).
@property(nonatomic, strong) NSMenu *menu;
@end

// The app bundle holding this plug-in (Mutible.app/Contents/PlugIns/
// MutibleDockTile.docktileplugin), or nil when the plug-in is not inside
// one (the GUI checks load it from build/).
static NSURL *MCDockTileAppURL(void) {
    NSURL *plugin = [NSBundle bundleForClass:[MutibleDockTilePlugIn class]].bundleURL;
    NSURL *app = plugin.URLByDeletingLastPathComponent.URLByDeletingLastPathComponent
                     .URLByDeletingLastPathComponent;
    if (![app.pathExtension isEqualToString:@"app"]) return nil;
    return app.URLByResolvingSymlinksInPath;
}

// That app, when it is running (this copy, not another with the same id).
static NSRunningApplication *MCDockTileRunningApp(NSURL *app) {
    if (!app) return nil;
    NSString *bundleId = [NSBundle bundleWithURL:app].bundleIdentifier;
    if (!bundleId.length) return nil;
    NSString *want = app.path;
    for (NSRunningApplication *r in [NSRunningApplication runningApplicationsWithBundleIdentifier:bundleId])
        if (!r.terminated && [r.bundleURL.URLByResolvingSymlinksInPath.path isEqualToString:want]) return r;
    return nil;
}

@implementation MutibleDockTilePlugIn

// The tile keeps the app's own icon, as installed.
- (void)setDockTile:(NSDockTile *)dockTile {
    (void)dockTile;
}

- (NSMenu *)dockMenu {
    if (MCDockTileRunningApp(MCDockTileAppURL())) {
        self.menu = nil;
        return nil;
    }
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@""];
    for (const DockItems::Item &it : DockItems::kItems) {
        NSMenuItem *item = [menu addItemWithTitle:@(it.title) action:@selector(chooseDockItem:)
                                    keyEquivalent:@""];
        item.target = self;
        item.representedObject = @(it.id);
    }
    self.menu = menu;
    return menu;
}

- (void)chooseDockItem:(NSMenuItem *)sender {
    NSString *item = sender.representedObject;
    NSURL *app = MCDockTileAppURL();
    if (![item isKindOfClass:[NSString class]] || !app) return;
    if (NSRunningApplication *running = MCDockTileRunningApp(app)) {
        [[NSDistributedNotificationCenter defaultCenter]
            postNotificationName:MCDockItemNotification object:app.path
                        userInfo:@{MCDockItemKey: item} deliverImmediately:YES];
        [running activateWithOptions:0];
        return;
    }
    NSWorkspaceOpenConfiguration *config = [NSWorkspaceOpenConfiguration configuration];
    config.arguments = @[ @(DockItems::kArgument), item ];
    config.allowsRunningApplicationSubstitution = NO;   // this copy, not another
    [[NSWorkspace sharedWorkspace] openApplicationAtURL:app configuration:config
                                      completionHandler:^(NSRunningApplication *launched, NSError *error) {
        (void)launched;
        if (error) NSLog(@"mutible's Dock menu could not open %@: %@", app.path, error);
    }];
}

@end
