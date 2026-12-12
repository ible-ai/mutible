// LoginPathSuite.mm — `make guitest SUITES=login_path`: a language server
// that only the login shell's PATH has (LoginPath.h). Started from the
// Dock, mutible has launchd's short PATH; rust-analyzer from keg-only
// rustup, on PATH only through ~/.zshrc, was "not installed" until the
// user typed its full path into the settings (round 13). Here the user's
// shell is a stand-in that prints a PATH with a scratch folder holding a
// scripted server (build/fakelsp) under a name no fixed folder has: the
// .rs file's server is not installed, the shell is asked, and the server
// starts without a restart, with that folder on its own PATH.
#import "Harness.h"
#import "Environment.h"
#import "EditorController.h"
#import "LoginPath.h"
#import "Lsp.h"
#import "LspServer.h"
#include "LoginShell.h"
#include <sys/stat.h>

namespace {
LspSession *Session(EditorController *c) { return [c valueForKey:@"lsp"]; }

// A shell that ignores its profile and prints `path` the way
// LoginShell::command's script does, with noise around it.
void WriteFakeShell(NSString *shell, NSString *path, NSString *argsFile) {
    NSString *marker = @(LoginShell::kMarker);
    MCGuiWriteFile(shell, [NSString stringWithFormat:
        @"#!/bin/sh\nprintf '%%s\\n' \"$@\" > '%@'\necho 'Welcome to the profile'\n"
        @"echo %@\necho '%@'\necho %@\necho 'a .zlogout'\n",
        argsFile, marker, path, marker]);
    chmod(shell.fileSystemRepresentation, 0755);
}
}  // namespace

MC_GUI_SUITE(login_path) {
    __block EditorController *c = nil;
    __block NSString *oldShell = nil;
    NSString *scratch = MCEnv(@"MC_GUI_SCRATCH");
    NSString *bin = [scratch stringByAppendingPathComponent:@"loginbin"];
    NSString *shell = [scratch stringByAppendingPathComponent:@"loginshell"];
    NSString *argsFile = [scratch stringByAppendingPathComponent:@"loginshell.args"];
    NSString *serverPath = [scratch stringByAppendingPathComponent:@"loginserver.path"];
    NSString *program = [bin stringByAppendingPathComponent:@"mc-login-rust-analyzer"];
    NSString *rs = MCGuiProjectFile(@"loginpath/src/main.rs");

    MCGuiWait(@"the launch's own question to the login shell is answered", 20, ^BOOL {
        return !MCLoginPathAsking();
    });
    MCGuiStep(@"a Rust server that only the login shell's PATH has", ^{
        c = MCGuiController();
        GCHECK(![MCLoginPathFolders() containsObject:bin]);
        NSString *cmd = MCGuiFakeLsp(@"loginra", @{@"name": @"rust-analyzer"}, nil, nil);
        [[NSFileManager defaultManager] createDirectoryAtPath:bin withIntermediateDirectories:YES
                                                   attributes:nil error:nil];
        // It writes down the PATH it was started with, then is the server.
        MCGuiWriteFile(program, [NSString stringWithFormat:
            @"#!/bin/sh\nprintf '%%s' \"$PATH\" > '%@'\nexec %@ \"$@\"\n", serverPath, cmd]);
        chmod(program.fileSystemRepresentation, 0755);
        MCGuiSetSettings(@"lsp.enabled = true\nlsp.rust = mc-login-rust-analyzer\n");
        MCGuiWriteFile(rs, @"fn main() {}\n");
        GCHECK([c showFile:rs]);
    });
    MCGuiWait(@"not installed: no folder searched has it", 20, ^BOOL {
        return [Session(c).missingServer isEqualToString:@"rust"];
    });
    MCGuiStep(@"the login shell says its PATH has the folder", ^{
        GCHECK(!Session(c).hasServer);
        GCHECK(MCFindProgram(@"mc-login-rust-analyzer") == nil);
        oldShell = MCEnv(@"SHELL");
        WriteFakeShell(shell, [bin stringByAppendingString:@":/usr/bin:/bin"], argsFile);
        MCSetEnv("SHELL", shell.fileSystemRepresentation);
        MCLoginPathAskAgain(YES);
    });
    MCGuiWait(@"the server starts for the open file, without a restart", 20, ^BOOL {
        return Session(c).hasServer && MCGuiFakeLspReceived(@"loginra", @"initialized").count > 0;
    });
    MCGuiStep(@"found after the fixed list, and on the server's own PATH", ^{
        GCHECK(Session(c).missingServer == nil);
        GCHECK_EQ_STR(MCFindProgram(@"mc-login-rust-analyzer"), program);
        NSArray<NSString *> *dirs = MCSearchDirs();
        const NSUInteger at = [dirs indexOfObject:bin];
        GCHECK(at != NSNotFound);
        GCHECK(at != NSNotFound && at > [dirs indexOfObject:@"/usr/bin"]);
        // Asked as a login, interactive shell.
        NSString *args = [NSString stringWithContentsOfFile:argsFile encoding:NSUTF8StringEncoding
                                                      error:nil];
        GCHECK([args hasPrefix:@"-l\n-i\n-c\n"]);
        NSString *path = [NSString stringWithContentsOfFile:serverPath
                                                   encoding:NSUTF8StringEncoding error:nil];
        GCHECK([[path componentsSeparatedByString:@":"] containsObject:bin]);
        if (![[path componentsSeparatedByString:@":"] containsObject:bin])
            MCGuiNote(@"the server's PATH: %@", path);
    });
    MCGuiStep(@"the folder leaves the login shell's PATH; servers off again", ^{
        WriteFakeShell(shell, @"/usr/bin:/bin", argsFile);
        MCLoginPathAskAgain(YES);
        MCGuiSetSettings(@"lsp.enabled = false\n");
        [c closeAllTabs:nil];
    });
    MCGuiWait(@"the folder is gone and so is the server", 20, ^BOOL {
        return !MCLoginPathAsking() && ![MCLoginPathFolders() containsObject:bin] &&
               !Session(c).hasServer;
    });
    MCGuiStep(@"the harness's shell back", ^{
        MCSetEnv("SHELL", oldShell.fileSystemRepresentation);
        GCHECK(MCFindProgram(@"mc-login-rust-analyzer") == nil);
        [[NSFileManager defaultManager] removeItemAtPath:bin error:nil];
    });
}
