// antigravity_usage_tests.inc — AntigravityUsage (agyusage:*): `agy usage
// --json` read and described. tests/fixtures/antigravity/usage/weekly.json
// is agy 1.6.1's own output (2026-12-20); the other shapes are the ones its
// changelog names (a count instead of a fraction, no figure, no reset, a
// group with no buckets) and failures, written in that shape.

#include "AntigravityUsage.h"

static void testAntigravityUsage() {
    using namespace AntigravityUsage;
    auto slurp = [](const char *path) {
        std::ifstream f(path, std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        return ss.str();
    };
    // 2026-12-21T03:00:00Z: 6 days 18 hours 17 minutes before the reset.
    const double now = AgentTranscript::parseTime("2026-12-21T03:00:00Z");

    GROUP("agyusage:parse");
    {
        const std::string weekly = slurp("tests/fixtures/antigravity/usage/weekly.json");
        CHECK(!weekly.empty());
        Report r;
        CHECK(parse(weekly, r) && r.ok && r.error.empty());
        CHECK(r.description.rfind("Within each group, models share a weekly limit.", 0) == 0);
        CHECK(r.groups.size() == 1 && r.groups[0].name == "Gemini Models" &&
              r.groups[0].description == "Models within this group: Gemini Helium, Gemini Hydrogen");
        CHECK(r.groups[0].buckets.size() == 1);
        const Bucket &b = r.groups[0].buckets[0];
        CHECK(b.id == "gemini-weekly" && b.name == "Weekly Limit Remaining" && b.window == "weekly");
        CHECK(std::fabs(b.remainingFraction - 0.9221975803375244) < 1e-12 && b.remainingAmount < 0);
        CHECK(b.resetTime == AgentTranscript::parseTime("2026-12-27T21:17:35Z") && b.resetTime > 0);
        // A warning printed before the JSON, and a trailing newline, do not
        // matter; the one the task gave (0.97...) reads the same way.
        CHECK(parse("Update available: 1.6.2\n" + weekly + "\n\n", r) && r.groups.size() == 1);
        // Failures: agy's words when it gave any.
        CHECK(!parse("", r) && r.error == "agy printed nothing");
        CHECK(!parse("Error: authentication required. Run agy login", r) &&
              r.error == "agy's answer is not JSON");
        CHECK(!parse("{\"status\":\"ERROR\",\"error\":\"authentication required\"}", r) &&
              r.error == "authentication required");
        CHECK(!parse("{\"status\":\"ERROR\",\"error\":{\"message\":\"no quota\"}}", r) &&
              r.error == "no quota");
        CHECK(!parse("{\"status\":\"ERROR\",\"response\":\"Could not load quota summary.\"}", r) &&
              r.error == "Could not load quota summary.");
        CHECK(!parse("{\"status\":\"CANCELED\"}", r) && r.error == "agy says CANCELED");
        CHECK(!parse("{\"status\":\"SUCCESS\",\"command\":{\"name\":\"usage\"}}", r) &&
              r.error == "agy's answer has no usage in it");
        CHECK(!parse("[1]", r) && !r.ok);
        // Out of range fractions are held to 0..1; anything not a number
        // is no figure.
        CHECK(parse("{\"status\":\"SUCCESS\",\"command\":{\"data\":{\"groups\":[{\"name\":\"G\","
                    "\"buckets\":[{\"window\":\"daily\",\"remaining_fraction\":1.5},"
                    "{\"window\":\"weekly\",\"remaining_fraction\":\"x\",\"remaining_amount\":-2},"
                    "7]}, 3]}}}",
                    r));
        CHECK(r.groups.size() == 1 && r.groups[0].buckets.size() == 2 &&
              r.groups[0].buckets[0].remainingFraction == 1 &&
              r.groups[0].buckets[1].remainingFraction < 0 &&
              r.groups[0].buckets[1].remainingAmount < 0 && r.groups[0].buckets[1].resetTime == 0);
    }

    GROUP("agyusage:describe");
    {
        Report r;
        parse(slurp("tests/fixtures/antigravity/usage/weekly.json"), r);
        std::vector<std::string> lines = describe(r, now);
        CHECK(lines.size() == 1);
        if (!lines.empty() &&
            lines[0] != "Gemini Models: 92% of the weekly limit left; it resets in 6 d 18 h.")
            std::printf("  line: %s\n", lines[0].c_str());
        CHECK(!lines.empty() &&
              lines[0] == "Gemini Models: 92% of the weekly limit left; it resets in 6 d 18 h.");
        // Past the reset (agy has not caught up): no reset said.
        lines = describe(r, AgentTranscript::parseTime("2026-12-28T00:00:00Z"));
        CHECK(lines.size() == 1 && lines[0] == "Gemini Models: 92% of the weekly limit left.");
        // A count, no figure, none left, a sliver, no window, a group with
        // only a description, and one with nothing.
        CHECK(parse("{\"status\":\"SUCCESS\",\"command\":{\"data\":{\"groups\":["
                    "{\"name\":\"Pro\",\"buckets\":[{\"window\":\"daily\",\"remaining_amount\":40,"
                    "\"reset_time\":\"2026-12-21T05:30:00Z\"},{\"window\":\"weekly\"},"
                    "{\"window\":\"weekly\",\"remaining_fraction\":0},"
                    "{\"window\":\"5-hour\",\"remaining_fraction\":0.004},"
                    "{\"name\":\"Credits\",\"remaining_amount\":2.5}]},"
                    "{\"name\":\"Workspace\",\"description\":\"Shared pool; ask your admin.\",\"buckets\":[]},"
                    "{\"name\":\"Empty\"}]}}}",
                    r));
        lines = describe(r, now);
        const std::vector<std::string> want = {
            "Pro: 40 left of the daily limit; it resets in 2 h 30 m.",
            "Pro: weekly limit, no figure given.",
            "Pro: none of the weekly limit left.",
            "Pro: under 1% of the 5-hour limit left.",
            "Pro: Credits, 2.5 left.",
            "Workspace: Shared pool; ask your admin.",
        };
        CHECK(lines == want);
        if (lines != want)
            for (const std::string &l : lines) std::printf("  line: %s\n", l.c_str());
        // Nothing at all; a failure.
        parse("{\"status\":\"SUCCESS\",\"command\":{\"data\":{\"groups\":[]}}}", r);
        CHECK(describe(r, now) == std::vector<std::string>{"Antigravity reports no limits for this account."});
        parse("{\"status\":\"ERROR\",\"error\":\"authentication required\"}", r);
        CHECK(describe(r, now) ==
              std::vector<std::string>{"Antigravity's usage could not be read: authentication required."});
        parse("{\"status\":\"ERROR\",\"response\":\"Could not load quota summary.\"}", r);
        CHECK(describe(r, now) == std::vector<std::string>{
                                      "Antigravity's usage could not be read: Could not load quota summary."});
    }

    GROUP("agyusage:command");
    {
        CHECK(shellLine("") == "exec 'agy' usage --json");
        CHECK(shellLine("agy") == "exec 'agy' usage --json");
        CHECK(shellLine("NO_COLOR=1 exec /opt/bin/agy --model m") == "exec '/opt/bin/agy' usage --json");
        CHECK(shellLine("'/opt/my tools/agy' --model m") == "exec '/opt/my tools/agy' usage --json");
        CHECK(shellLine("~/.local/bin/agy --effort high") == "exec ~/'.local/bin/agy' usage --json");
        CHECK(shellLine("\"/opt/it's/agy\" -i x") == "exec '/opt/it'\\''s/agy' usage --json");
        CHECK(AgentHarness::programPathOf("FOO=1 env -u X /opt/bin/agy -i 'x'") == "/opt/bin/agy" &&
              AgentHarness::programOf("FOO=1 env -u X /opt/bin/agy -i 'x'") == "agy");
        CHECK(failureLine(127, "zsh:1: command not found: agy\n") ==
              "Antigravity's usage could not be read: agy was not found (zsh:1: command not found: agy).");
        CHECK(failureLine(1, "\n\nError: authentication required\nmore\n") ==
              "Antigravity's usage could not be read: agy exited with status 1 (Error: authentication "
              "required).");
        CHECK(failureLine(2, "") == "Antigravity's usage could not be read: agy exited with status 2.");
        // A tool under another name (agent.harness = antigravity): it is
        // the one asked, and every message names it.
        const std::string corp = "CORP_ENV=1 /opt/corp/bin/jetski --profile work";
        CHECK(shellLine(corp) == "exec '/opt/corp/bin/jetski' usage --json");
        const std::string name = AgentHarness::programName(AgentHarness::Kind::Antigravity, corp);
        CHECK(name == "jetski");
        CHECK(failureLine(127, "", name) == "Antigravity's usage could not be read: jetski was not found.");
        CHECK(failureLine(3, "", name) ==
              "Antigravity's usage could not be read: jetski exited with status 3.");
        Report jr;
        CHECK(!parse("", jr, name) && jr.error == "jetski printed nothing");
        CHECK(!parse("nope", jr, name) && jr.error == "jetski's answer is not JSON");
        CHECK(!parse("{\"status\":\"CANCELED\"}", jr, name) && jr.error == "jetski says CANCELED");
        CHECK(!parse("{\"status\":\"SUCCESS\"}", jr, name) &&
              jr.error == "jetski's answer has no usage in it");
        CHECK(describe(jr, 0).size() == 1 &&
              describe(jr, 0)[0].find("agy") == std::string::npos);
        CHECK(kMinInterval >= 60);
    }
}
