// antigravity_grants_tests.inc — AntigravityGrants (agygrants:*): whether
// Antigravity's Default mode will edit files in a folder without asking,
// foreseen from the folder, the TMPDIR it is started with and its
// settings.json. Each of .grades/agy-default-mode.md's twelve runs against
// agy 1.6.1 is a case (agygrants:runs), with its folders as they were:
// $TMPDIR is /var/folders/xy/abc/T/ (resolved, /private/var/...), the home
// /Users/me.

#include "AntigravityGrants.h"

static void testAntigravityGrants() {
    using namespace AntigravityGrants;
    const std::string kHome = "/Users/me";
    const std::string kTmp = "/private/var/folders/xy/abc/T";   // resolved
    auto in = [&](const std::string &folder, const std::string &settings = "",
                  const std::string &temp = "/private/var/folders/xy/abc/T") {
        Inputs i;
        i.folder = folder;
        i.tempDir = temp;
        i.home = kHome;
        i.rules = AntigravityGrants::parseSettings(settings);
        return i;
    };
    const std::string kTempReason =
        "This folder is inside the temporary folder, where Antigravity writes without asking";

    GROUP("agygrants:runs");
    {
        // 1. A folder under $TMPDIR, no settings: edited unasked.
        Forecast f = foresee(in(kTmp + "/agyrule/r1/work"));
        CHECK(f.unasked && !f.partly && !f.everyMode && f.reason == kTempReason && f.rule.empty());
        // 2. trustedWorkspaces names the folder: no difference.
        f = foresee(in(kTmp + "/agyrule/r2/work",
                       "{\"trustedWorkspaces\": [\"" + kTmp + "/agyrule/r2/work\"]}"));
        CHECK(f.unasked && f.reason == kTempReason);
        // 3. A folder under the home folder, no settings: asked.
        f = foresee(in(kHome + "/agyrule-probe/r3/work"));
        CHECK(!f.unasked && f.reason == "Antigravity asks before each edit here");
        // 4. Under $TMPDIR without --sandbox: the sandbox is no input; as 1.
        CHECK(foresee(in(kTmp + "/agyrule/r4/work")).unasked);
        // 5. /private/tmp while TMPDIR is set: only the one folder is
        // granted, so asked.
        CHECK(!foresee(in("/private/tmp/agyrule-probe/r5/work")).unasked);
        // 6. Under the home folder, with TMPDIR pointed above it: unasked.
        f = foresee(in(kHome + "/agyrule-probe/r6/work", "", kHome + "/agyrule-probe/r6"));
        CHECK(f.unasked && f.reason == kTempReason);
        // 7. A folder under the home folder, the file edited in $TMPDIR:
        // the folder's forecast asks (the pane's after-the-fact mark sees
        // the edit, acp-pane:temp-grant-judged).
        CHECK(!foresee(in(kHome + "/agyrule-probe/r7/work")).unasked);
        CHECK(within(kTmp + "/agyrule/r7/outside/words.txt", kTmp));
        // 8. TMPDIR empty: Go's /tmp, which is /private/tmp resolved.
        CHECK(tempGrant("") == "/tmp");
        f = foresee(in("/private/tmp/agyrule-probe/r8/work", "", tempGrant("")));
        CHECK(f.unasked && f.reason == kTempReason);
        f = foresee(in("/private/tmp/agyrule-probe/r8/work", "", "/private/tmp"));
        CHECK(f.unasked);
        // 9. An ask rule on the folder beats the temp grant.
        const std::string r9 = kTmp + "/agyrule/r9/work";
        f = foresee(in(r9, "{\"permissions\":{\"ask\":[\"write_file(" + r9 + ")\"]}}"));
        CHECK(!f.unasked && f.rule == "write_file(" + r9 + ")");
        CHECK(f.reason == "Antigravity's settings ask before writing here: write_file(" + r9 + ")");
        // 10. strict asks, even before reads.
        f = foresee(in(kTmp + "/agyrule/r10/work", "{\"toolPermission\":\"strict\"}"));
        CHECK(!f.unasked && f.rule == "\"toolPermission\": \"strict\"");
        // 11. An allow rule on a folder under the home folder: unasked.
        const std::string r11 = kHome + "/agyrule-probe/r11/work";
        f = foresee(in(r11, "{\"permissions\":{\"allow\":[\"write_file(" + r11 + ")\"]}}"));
        CHECK(f.unasked && !f.partly && f.rule == "write_file(" + r11 + ")");
        CHECK(f.reason ==
              "Antigravity's settings allow writing here without asking: write_file(" + r11 + ")");
        // 12. allowNonWorkspaceAccess: no difference, asked.
        CHECK(!foresee(in(kHome + "/agyrule-probe/r12/work", "{\"allowNonWorkspaceAccess\": true}"))
                   .unasked);
    }

    GROUP("agygrants:order");
    {
        const std::string work = kHome + "/work";
        // always-proceed never asks, in any mode; strict and an ask rule
        // come before it.
        Forecast f = foresee(in(work, "{\"toolPermission\":\"always-proceed\"}"));
        CHECK(f.unasked && f.everyMode &&
              f.reason == "Antigravity's settings say never to ask: \"toolPermission\": "
                          "\"always-proceed\"");
        f = foresee(in(work, "{\"toolPermission\":\"always-proceed\",\"permissions\":{\"deny\":"
                             "[\"write_file(*)\"]}}"));
        CHECK(!f.unasked && f.reason == "Antigravity's settings refuse writing here: write_file(*)");
        CHECK(!foresee(in(kTmp + "/w", "{\"toolPermission\":\"Strict\"}")).unasked);
        // A read_file ask or deny rule asks too (the evidence's rule).
        CHECK(!foresee(in(kTmp + "/w", "{\"permissions\":{\"deny\":[\"read_file(" + kTmp + ")\"]}}"))
                   .unasked);
        // Deny beats allow; write_file(*) allows everything.
        f = foresee(in(work, "{\"permissions\":{\"allow\":[\"write_file(*)\"],"
                             "\"ask\":[\"write_file(" + work + ")\"]}}"));
        CHECK(!f.unasked);
        f = foresee(in(work, "{\"permissions\":{\"allow\":[\"command(ls)\",\"write_file(*)\"]}}"));
        CHECK(f.unasked && f.rule == "write_file(*)");
        // The temp grant is said before an allow rule.
        f = foresee(in(kTmp + "/w", "{\"permissions\":{\"allow\":[\"write_file(*)\"]}}"));
        CHECK(f.unasked && f.reason == kTempReason);
        // Leaning towards warning: an ask rule that may cover only part of
        // the folder leaves the temp grant's warning.
        f = foresee(in(kTmp + "/w", "{\"permissions\":{\"ask\":[\"write_file(" + kTmp +
                                        "/w/*.py)\"]}}"));
        CHECK(f.unasked && f.reason == kTempReason);
        // Other tools' rules and other modes' settings say nothing of it.
        CHECK(!foresee(in(work, "{\"agentMode\":\"auto\",\"permissions\":{\"allow\":"
                                "[\"command(*)\",\"read_file(*)\"]}}"))
                   .unasked);
        // The agent's name as configured.
        Inputs named = in(kTmp + "/w");
        named.agentName = "Corp Agent";
        CHECK(foresee(named).reason ==
              "This folder is inside the temporary folder, where Corp Agent writes without asking");
    }

    GROUP("agygrants:patterns");
    {
        const std::string work = kHome + "/code/work";
        auto c = [&](const std::string &rule) { return covers(rule, "write_file", work, kHome); };
        CHECK(c("write_file(*)") == Cover::Yes && c("write_file(**)") == Cover::Yes);
        CHECK(c("write_file(" + work + ")") == Cover::Yes);
        CHECK(c("write_file(" + work + "/)") == Cover::Yes);
        CHECK(c("write_file(" + kHome + ")") == Cover::Yes);           // a folder above it
        CHECK(c("write_file(" + kHome + "/code/**)") == Cover::Yes);
        CHECK(c("write_file(" + work + "/**/*)") == Cover::Yes);
        CHECK(c(" write_file( ~/code ) ") == Cover::Yes);              // ~ is the home folder
        CHECK(c("write_file(~)") == Cover::Yes);
        CHECK(c("write_file(/)") == Cover::Yes);
        // Not it: a sibling whose name starts the same, another folder, a
        // climb, another tool, nothing named.
        CHECK(c("write_file(" + work + "2)") == Cover::No);
        CHECK(c("write_file(/opt/x)") == Cover::No);
        CHECK(c("write_file(" + work + "/../other)") == Cover::No);
        CHECK(c("read_file(*)") == Cover::No && c("command(*)") == Cover::No);
        CHECK(c("write_file()") == Cover::No && c("write_files(*)") == Cover::No);
        CHECK(c("write_file(*") == Cover::No);
        // Only some of it, or not plain: a file or folder inside it, a glob
        // reaching into it, a relative path, the tool's name alone.
        CHECK(c("write_file(" + work + "/src)") == Cover::Maybe);
        CHECK(c("write_file(" + work + "/*.md)") == Cover::Maybe);
        CHECK(c("write_file(" + kHome + "/*/work)") == Cover::Maybe);
        CHECK(c("write_file(" + kHome + "/code/*)") == Cover::Maybe);
        CHECK(c("write_file(/opt/*)") == Cover::No);
        CHECK(c("write_file(src/**)") == Cover::Maybe && c("write_file(.)") == Cover::Maybe);
        CHECK(c("write_file") == Cover::Maybe);
        // /var and /private/var are one.
        CHECK(covers("write_file(/var/folders/xy)", "write_file", kTmp + "/w", kHome) == Cover::Yes);
        // An allow rule that may cover part of it warns, saying so.
        Forecast f = foresee(in(work, "{\"permissions\":{\"allow\":[\"write_file(" + work +
                                          "/docs)\"]}}"));
        CHECK(f.unasked && f.partly &&
              f.reason == "Antigravity's settings may allow writing some files here without "
                          "asking: write_file(" + work + "/docs)");
        // A plain allow after a partial one is the one said.
        f = foresee(in(work, "{\"permissions\":{\"allow\":[\"write_file(" + work +
                                 "/docs)\",\"write_file(" + work + ")\"]}}"));
        CHECK(f.unasked && !f.partly && f.rule == "write_file(" + work + ")");
    }

    GROUP("agygrants:within");
    {
        CHECK(within("/var/folders/xy/T/a", "/private/var/folders/xy/T/"));
        CHECK(within("/private/tmp/x", "/tmp") && within("/tmp", "/private/tmp"));
        CHECK(within("/a//b/c", "/a/b"));
        CHECK(!within("/a/bc", "/a/b") && !within("/a/b/../c", "/a/b") && !within("/a/b/..", "/a/b"));
        CHECK(!within("a/b", "/a") && !within("", "/a") && !within("/a", ""));
        CHECK(within("/anything", "/"));
    }

    GROUP("agygrants:settings");
    {
        // A missing or unreadable file (""), text that is not an object,
        // and odd entries: no rules.
        CHECK(AntigravityGrants::parseSettings("") == Rules());
        CHECK(AntigravityGrants::parseSettings("not json") == Rules());
        CHECK(AntigravityGrants::parseSettings("[\"write_file(*)\"]") == Rules());
        Rules r = AntigravityGrants::parseSettings("\xEF\xBB\xBF{\"toolPermission\": \"strict\", \"permissions\": "
                                "{\"allow\": [\"write_file(*)\", 3, null], \"ask\": \"x\", "
                                "\"deny\": [\"command(rm)\"]}}");
        CHECK(r.toolPermission == "strict");
        CHECK((r.allow == std::vector<std::string>{"write_file(*)"}) && r.ask.empty());
        CHECK((r.deny == std::vector<std::string>{"command(rm)"}));
        // The owner's own settings (two keys, no permissions): no rules.
        CHECK(AntigravityGrants::parseSettings("{\"enableTelemetry\": false, \"trustedWorkspaces\": "
                            "[\"/Users/me/Code/public/minicode\"]}") == Rules());
        CHECK(AntigravityGrants::parseSettings("{\"permissions\": []}") == Rules());
    }
}
