// AntigravitySettingsWatch.h — Antigravity's own settings file,
// <antigravity home>/antigravity-cli/settings.json (the folder is
// AgentModel::defaultAntigravityDir: agent.antigravity-home, ~/.gemini by
// default, never a name written here), read and watched for the
// Conversation pane's forecast of whether Default edits without asking
// (src/AntigravityGrants.h, Acp::Pane::setGrants), as the Mac's
// MCAntigravitySettingsWatch. Read only: mutible never writes it, and never
// changes agy's settings to make it ask.
//
// One for the app, made when a pane's agent first starts. The file is
// watched with GFileMonitor (inotify): the file itself, for a write in place,
// its creation, deletion and replacement by a rename (an editor's atomic
// save), and the nearest folder above it that exists, so a folder made later
// moves the watch down to it. agy's own files beside it fire events too, so
// it is read again only when its inode, size or time moved. A missing or
// unreadable file, or one over 4 MB, is no rules. When the rules read, or
// the folder, change, the listeners are told. agent.antigravity-home
// changing moves the watch (homeMayHaveMoved).
#pragma once

#include <functional>
#include <string>

#include "AntigravityGrants.h"

namespace AntigravitySettingsWatch {

// Its antigravity-cli folder, and the settings file in it.
const std::string& folder();
const std::string& path();
// What the file said when last read.
const AntigravityGrants::Rules& rules();
// Reads it again now (a pane's agent starting), the watch made the first
// time; the listeners are told when the rules changed.
void reread();
// The settings changed: agent.antigravity-home may name another folder.
void homeMayHaveMoved();
// Told, on the main loop, after the rules or the folder changed.
int listen(std::function<void()> fn);
void unlisten(int id);

}  // namespace AntigravitySettingsWatch
