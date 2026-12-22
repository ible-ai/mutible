// AntigravitySettingsWatch.h — Objective-C++. Antigravity's own settings
// file, <antigravity home>/antigravity-cli/settings.json (the folder is
// MCAgentModel defaultAntigravityDir: agent.antigravity-home, ~/.gemini by
// default, never a name written here), read and watched for the
// Conversation pane's forecast of whether Default edits without asking
// (AntigravityGrants.h, Acp::Pane::setGrants). Read only: mutible never
// writes it, and never changes agy's settings to make it ask.
//
// One per app, made when a pane first wants it. The file is watched with
// kqueue (dispatch vnode sources): the file itself while it is there, for a
// write in place, and the nearest folder above it that exists, for its
// creation, deletion or replacement by a rename (an editor's atomic save).
// A missing or unreadable file, or one over 4 MB, is no rules. When the
// rules read, or the folder, change, MCAntigravitySettingsDidChange is
// posted. agent.antigravity-home changing moves the watch.
#import <Foundation/Foundation.h>

#include "AntigravityGrants.h"

NS_ASSUME_NONNULL_BEGIN

extern NSNotificationName const MCAntigravitySettingsDidChangeNotification;

@interface MCAntigravitySettingsWatch : NSObject
+ (instancetype)shared;
- (instancetype)init NS_UNAVAILABLE;
// Its antigravity-cli folder, and the settings file in it.
@property(nonatomic, readonly, copy) NSString *folder;
@property(nonatomic, readonly, copy) NSString *path;
// What the file said when last read.
- (const AntigravityGrants::Rules &)rules;
// Reads it again now (a pane's agent starting); posts when it changed.
- (void)reread;
@end

NS_ASSUME_NONNULL_END
