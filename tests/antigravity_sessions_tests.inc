// antigravity_sessions_tests.inc — the `agysessions:*` groups of
// run_tests.cpp: Antigravity's sessions in the Agents panel
// (AntigravitySessions.h, AgentTranscript::antigravity(), the index's
// catalog, the Evidence page and a file's changes from agy's transcripts).
// Included after agent_harness_tests.inc.
//
// tests/fixtures/antigravity/cli is a ~/.gemini/antigravity-cli tree: two
// sessions recorded from agy 1.1.22 (a read, and an edit whose command -p
// refused), their paths made @FOLDER@, beside a written subagent, another
// folder's session (@OTHER@) and mutible's own Cmd+I run; its database is
// conversation_summaries.sql, run here into a scratch copy.

#include "AntigravitySessions.h"
#include "AgentEdits.h"

#include <sqlite3.h>

namespace agysess {

namespace fsys = std::filesystem;

const char *const kRead = "a3d5fea4-a1b2-47fb-bb05-8e56cb205ab5";
const char *const kEdit = "7ec2b6ba-9d49-467b-b8ac-4f2a7ad7407e";
const char *const kSub = "5b1c0e2a-7d3f-4c1e-9a6b-2f8e4d0c9b31";

std::string slurp(const fsys::path &p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string replaced(std::string s, const std::string &from, const std::string &to) {
    for (size_t i = s.find(from); i != std::string::npos; i = s.find(from, i + to.size()))
        s.replace(i, from.size(), to);
    return s;
}

// <home>/.gemini/antigravity-cli from the fixtures, with the folders put
// in; the database made by sqlite3 from the SQL, in WAL mode as agy keeps
// it. Returns the cli folder.
std::string buildHome(const fsys::path &home, const std::string &folder, const std::string &other) {
    const fsys::path from = "tests/fixtures/antigravity/cli";
    const fsys::path cli = home / ".gemini/antigravity-cli";
    for (auto &e : fsys::recursive_directory_iterator(from)) {
        if (!e.is_regular_file() || e.path().extension() != ".jsonl") continue;
        const fsys::path to = cli / fsys::relative(e.path(), from);
        fsys::create_directories(to.parent_path());
        std::ofstream(to, std::ios::binary)
            << replaced(replaced(slurp(e.path()), "@FOLDER@", folder), "@OTHER@", other);
    }
    const std::string sql = replaced(replaced(slurp(from / "conversation_summaries.sql"), "@FOLDER@", folder),
                                     "@OTHER@", other);
    sqlite3 *db = nullptr;
    const std::string dbPath = (cli / "conversation_summaries.db").string();
    if (sqlite3_open(dbPath.c_str(), &db) == SQLITE_OK) {
        sqlite3_exec(db, "PRAGMA journal_mode=WAL", nullptr, nullptr, nullptr);
        sqlite3_exec(db, sql.c_str(), nullptr, nullptr, nullptr);
    }
    sqlite3_close(db);
    return cli.string();
}

}  // namespace agysess

static void testAntigravitySessions() {
    using namespace AntigravitySessions;
    namespace fsys = std::filesystem;
    using AgentTranscript::Block;
    using AgentTranscript::Line;

    GROUP("agysessions:uris");
    {
        CHECK(pathFromFileUri("file:///Users/a/My%20Code/") == "/Users/a/My Code");
        CHECK(pathFromFileUri("file://localhost/x/y") == "/x/y");
        CHECK(pathFromFileUri("file://server/x").empty());
        CHECK(pathFromFileUri("https://x/y").empty());
        CHECK(pathFromFileUri("file:///a%00b").empty());
        CHECK(workspacePaths("[\"file:///a\",\"file:///b/c\",\"file:///a\"]") ==
              (std::vector<std::string>{"/a", "/b/c"}));
        // Cut short by the reader's cap: the whole URIs before the cut.
        CHECK(workspacePaths("[\"file:///a\",\"file:///b/c\",\"file:///d/e") ==
              (std::vector<std::string>{"/a", "/b/c"}));
        CHECK(workspacePaths("[]").empty() && workspacePaths("").empty());
        CHECK(workspacePaths("[{\"uri\":\"file:///o\"}]") == std::vector<std::string>{"/o"});
        CHECK(transcriptPath("/h/brain", "abc") == "/h/brain/abc/.system_generated/logs/transcript.jsonl");
        CHECK(transcriptPath("/h/brain", "../x").empty() && transcriptPath("/h/brain", "..").empty());
        CHECK(cliDir(AgentHarness::antigravityHome("", "/Users/u/")) ==
              "/Users/u/.gemini/antigravity-cli");
        CHECK(cliDir("/Volumes/w/corp-agent/") == "/Volumes/w/corp-agent/antigravity-cli");
        Summary s;
        s.status = "CASCADE_RUN_STATUS_IDLE";
        CHECK(finished(s));
        s.notFullyIdle = true;
        CHECK(!finished(s));
        s.notFullyIdle = false;
        s.status = "CASCADE_RUN_STATUS_RUNNING";
        CHECK(!finished(s));
        s.killed = true;
        CHECK(finished(s));
        s.preview = "  You are the inline agent of mutible, a code editor.";
        CHECK(isInlineRun(s));
        s.preview = "Ask: You are the inline agent of mutible";
        CHECK(!isInlineRun(s));
    }

    char tmpl[] = "/tmp/mc-agysess-XXXXXX";
    const char *made = mkdtemp(tmpl);
    CHECK(made != nullptr);
    if (!made) return;
    const fsys::path root = fsys::path(made);
    const std::string folder = (root / "demo").string(), other = (root / "elsewhere").string();
    fsys::create_directories(folder);
    fsys::create_directories(other);
    std::ofstream(root / "demo/a.py") << "print(\"hello\")\n";
    const std::string cli = agysess::buildHome(root / "home", folder, other);
    const std::string db = databasePath(cli), brain = brainDir(cli);
    const std::string readT = transcriptPath(brain, agysess::kRead);
    const std::string editT = transcriptPath(brain, agysess::kEdit);
    const std::string subT = transcriptPath(brain, agysess::kSub);
    const AgentTranscript::Fs fs = AgentTranscript::posixFs();

    GROUP("agysessions:database");
    {
        std::vector<Summary> rows;
        std::string why;
        CHECK(read(db, &rows, &why));
        if (!why.empty()) std::printf("    why: %s\n", why.c_str());
        CHECK(rows.size() == 5);
        const Summary *edit = nullptr;
        for (const Summary &s : rows)
            if (s.id == agysess::kEdit) edit = &s;
        CHECK(edit != nullptr);
        if (edit) {
            CHECK(edit->preview ==
                  "Change a.py to print hello instead of hi, then run python3 a.py to check it.");
            CHECK(edit->title.empty() && edit->steps == 7 && edit->parentId.empty());
            CHECK(edit->workspaces == std::vector<std::string>{folder});
            CHECK(edit->status == "CASCADE_RUN_STATUS_IDLE" && finished(*edit));
            // 2026-12-20 21:20:39.586107+00:00
            CHECK(edit->lastModified > 1797801639.5 && edit->lastModified < 1797801639.6);
            CHECK(!edit->killed && !edit->notFullyIdle);
        }
        // Read only: the file is as it was, and nothing was made beside
        // it (macOS's SQLite may keep the closed writer's -wal and -shm;
        // without them it opens immutable).
        const std::string before = agysess::slurp(db);
        const bool shm = fsys::exists(db + "-shm"), wal = fsys::exists(db + "-wal");
        CHECK(read(db, &rows, nullptr));
        CHECK(agysess::slurp(db) == before);
        CHECK(fsys::exists(db + "-shm") == shm && fsys::exists(db + "-wal") == wal);
        CHECK(!fsys::exists(db + "-journal"));
        // While agy holds it open (WAL, its -shm there), a session it has
        // just added and not yet checkpointed is seen.
        sqlite3 *w = nullptr;
        CHECK(sqlite3_open(db.c_str(), &w) == SQLITE_OK);
        sqlite3_exec(w, "PRAGMA wal_autocheckpoint=0", nullptr, nullptr, nullptr);
        const std::string add =
            "INSERT INTO conversation_summaries (conversation_id,preview,last_modified_time,"
            "workspace_uris,status,last_user_input_time) VALUES ('new-1','Just started',"
            "'2026-12-20 22:00:00+00:00','[\"file://" + folder +
            "\"]','CASCADE_RUN_STATUS_RUNNING','2026-12-20 22:00:00+00:00')";
        CHECK(sqlite3_exec(w, add.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK);
        CHECK(fsys::exists(db + "-shm"));
        CHECK(read(db, &rows, &why) && rows.size() == 6);
        bool sawNew = false;
        for (const Summary &s : rows)
            if (s.id == "new-1") sawNew = !finished(s);
        CHECK(sawNew);
        sqlite3_exec(w, "DELETE FROM conversation_summaries WHERE conversation_id = 'new-1'", nullptr,
                     nullptr, nullptr);
        sqlite3_close(w);
        // Missing, or not a database.
        CHECK(!read((root / "none.db").string(), &rows, &why) && rows.empty());
        std::ofstream(root / "junk.db") << "not a database";
        CHECK(!read((root / "junk.db").string(), &rows, &why));
        // The catalog: mutible's own Cmd+I run left out, each with its
        // transcript.
        std::vector<Summary> all;
        CHECK(read(db, &all, nullptr));
        std::vector<AgentIndex::CatalogEntry> cat = catalog(all, brain);
        CHECK(cat.size() == 4);
        bool inline_ = false, sub = false;
        for (const AgentIndex::CatalogEntry &c : cat) {
            if (c.preview.compare(0, 20, "You are the inline a") == 0) inline_ = true;
            if (c.sessionId == agysess::kSub) sub = c.parentId == agysess::kEdit && c.transcript == subT;
        }
        CHECK(!inline_ && sub);
        CHECK(catalogReader(cli)().size() == 4);
        CHECK(catalogReader((root / "nothing").string())().empty());
    }

    GROUP("agysessions:format");
    {
        const AgentTranscript::Format &f = AgentTranscript::antigravity();
        CHECK(&AgentTranscript::formatFor(editT) == &f);
        CHECK(&AgentTranscript::formatFor("/h/.claude/projects/-x/s.jsonl") ==
              &AgentTranscript::claudeCode());
        std::vector<Line> lines;
        AgentTranscript::Tail tail;
        tail.path = editT;
        AgentTranscript::ReadStats st;
        CHECK(tail.read(fs, f, [&](const Line &l) { lines.push_back(l); return true; }, nullptr, &st));
        CHECK(st.badLines == 0 && lines.size() == 7);
        if (lines.size() == 7) {
            // The prompt is the <USER_REQUEST>, not agy's metadata.
            CHECK(lines[0].type == "user" && lines[0].prompt && lines[0].blocks.size() == 1);
            CHECK(lines[0].blocks[0].text ==
                  "Change a.py to print hello instead of hi, then run python3 a.py to check it.");
            CHECK(lines[0].time > 1797801631 && lines[0].time < 1797801633);
            // read_file as Read, its Path decoded from its JSON string.
            CHECK(lines[1].type == "assistant" && lines[1].blocks.size() == 1);
            const Block &r = lines[1].blocks[0];
            CHECK(r.kind == Block::Kind::ToolUse && r.name == "Read" && r.id == "agy-step-2");
            CHECK(r.filePath == folder + "/a.py");
            CHECK(lines[2].blocks.size() == 1 && lines[2].blocks[0].kind == Block::Kind::ToolResult &&
                  lines[2].blocks[0].id == "agy-step-2" && !lines[2].blocks[0].isError);
            CHECK(AgentTranscript::readOutputText(fs, editT, lines[2].blocks[0].output, 4096)
                      .find("print(\"hi\")") != std::string::npos);
            const Block &e = lines[3].blocks[0];
            CHECK(e.name == "Edit" && e.filePath == folder + "/a.py" && e.id == "agy-step-4" &&
                  !e.input.empty());
            const Block &c = lines[5].blocks[0];
            CHECK(c.name == "Bash" && c.command == "python3 a.py" && c.description == "Run a.py");
            // The refused command: an error, its output the error's text.
            const Block &x = lines[6].blocks[0];
            CHECK(x.kind == Block::Kind::ToolResult && x.id == "agy-step-6" && x.isError);
            CHECK(AgentTranscript::readOutputText(fs, editT, x.output, 4096)
                      .find("user denied permission to run command") != std::string::npos);
        }
        // transcript_full.jsonl's raw values read the same; a line that is
        // not one of agy's is refused; several calls answered in order.
        Line l;
        const std::string full =
            "{\"step_index\":5,\"source\":\"MODEL\",\"type\":\"PLANNER_RESPONSE\",\"status\":\"DONE\","
            "\"created_at\":\"2026-12-20T21:20:37Z\",\"content\":\"Checking.\",\"tool_calls\":["
            "{\"name\":\"run_command\",\"args\":{\"CommandLine\":\"make test\",\"WaitMsBeforeAsync\":5000}},"
            "{\"name\":\"grep_search\",\"args\":{\"Query\":\"\\\"TODO\\\"\",\"SearchPath\":\"\\\"/p\\\"\"}},"
            "{\"name\":\"list_dir\",\"args\":{\"DirectoryPath\":\"\\\"/p/src\\\"\"}}]}";
        CHECK(f.parseLine(full.data(), full.size(), 0, &l));
        CHECK(l.blocks.size() == 4 && l.messageId == "agy-step-5");
        if (l.blocks.size() == 4) {
            CHECK(l.blocks[0].kind == Block::Kind::Text && l.blocks[0].text == "Checking.");
            CHECK(l.blocks[1].name == "Bash" && l.blocks[1].command == "make test" &&
                  l.blocks[1].id == "agy-step-6");
            CHECK(l.blocks[2].name == "Grep" && l.blocks[2].pattern == "TODO" &&
                  l.blocks[2].searchPath == "/p" && l.blocks[2].id == "agy-step-7");
            CHECK(l.blocks[3].name == "list_dir" && l.blocks[3].filePath == "/p/src");
        }
        const std::string claude = "{\"type\":\"user\",\"sessionId\":\"s\"}";
        CHECK(!f.parseLine(claude.data(), claude.size(), 0, &l));
        const std::string broken = "{\"type\":\"GENERIC\",";
        CHECK(!f.parseLine(broken.data(), broken.size(), 0, &l));
    }

    GROUP("agysessions:index");
    {
        AgentIndex::Options opt;
        opt.catalog = catalogReader(cli);
        AgentIndex::Index index(fs, opt, AgentTranscript::antigravity());
        index.setFolder(folder);
        CHECK(index.refresh());
        std::vector<AgentIndex::Index::Row> rows = index.rows();
        CHECK(rows.size() == 3);
        if (rows.size() == 3) {
            // Newest first, the subagent under the session that started it.
            const AgentIndex::Session &e = *rows[0].session, &s = *rows[1].session,
                                      &r = *rows[2].session;
            CHECK(e.transcript == editT && rows[0].depth == 0);
            CHECK(s.transcript == subT && rows[1].depth == 1 && s.parent == editT);
            CHECK(s.agentId == agysess::kSub && s.sessionId == agysess::kEdit);
            CHECK(r.transcript == readT && rows[2].depth == 0);
            CHECK(e.sessionId == agysess::kEdit && e.cwd == folder);
            CHECK(e.description ==
                  "Change a.py to print hello instead of hi, then run python3 a.py to check it.");
            CHECK(e.finished && !e.running(e.written + 1));
            CHECK(e.bashCommands == 1 && e.toolUses == 3 && e.prompts == 1);
            CHECK(e.filesTouched() == 1 && e.files.size() == 1);
            if (!e.files.empty()) {
                CHECK(e.files[0].path == folder + "/a.py" && e.files[0].edits == 1 &&
                      e.files[0].failed == 0 && e.files[0].place == AgentIndex::Place::Main);
            }
            CHECK(r.description == "Read a.py and say what it prints. Change nothing.");
            CHECK(r.filesTouched() == 0 && r.toolUses == 1);
            CHECK(r.started > 1797801454 && r.lastActivity >= 1797801459);
        }
        // Nothing changed: nothing read again.
        AgentIndex::RefreshStats rs;
        CHECK(!index.refresh(&rs));
        CHECK(rs.read == 0 && rs.bytesRead == 0);
        // A step added: only it is read.
        const std::string more =
            "{\"step_index\":4,\"source\":\"MODEL\",\"type\":\"PLANNER_RESPONSE\",\"status\":\"DONE\","
            "\"created_at\":\"2026-12-20T21:30:00Z\",\"content\":\"It prints hi.\"}\n";
        std::ofstream(readT, std::ios::app | std::ios::binary) << more;
        CHECK(index.refresh(&rs));
        CHECK(rs.read == 1 && rs.bytesRead == more.size());
        // The other folder sees only its own session.
        index.setFolder(other);
        CHECK(index.refresh());
        rows = index.rows();
        CHECK(rows.size() == 1 && rows[0].session->description == "Fix the build.");

        // Two indexes' rows as one list, groups kept, newest first.
        AgentIndex::Index a(fs, opt, AgentTranscript::antigravity());
        a.setFolder(folder);
        a.refresh();
        AgentIndex::Index none(fs, AgentIndex::Options(), AgentTranscript::claudeCode());
        // (The read session is newest now, with its added step.)
        const std::vector<AgentIndex::Index::Row> own = a.rows();
        std::vector<AgentIndex::Index::Row> merged = AgentIndex::mergeRows(none.rows(), own);
        CHECK(merged.size() == 3 && own.size() == 3);
        for (size_t i = 0; i < merged.size() && i < own.size(); i++)
            CHECK(merged[i].session == own[i].session && merged[i].depth == own[i].depth);
        if (own.size() == 3) {
            CHECK(own[0].session->transcript == readT && own[2].depth == 1);
        }
        std::vector<AgentIndex::Index::Row> twice = AgentIndex::mergeRows(own, own);
        CHECK(twice.size() == 6);
        if (twice.size() == 6) {
            CHECK(twice[0].session == twice[1].session && twice[2].session == twice[4].session);
            CHECK(twice[2].depth == 0 && twice[3].depth == 1 && twice[5].depth == 1);
        }
    }

    GROUP("agysessions:open-files");
    {
        // As libproc lists agy 1.6.2's open files: its log, the summaries
        // database, the current conversation's files, its presence lock and
        // its brain folder, and folders it watches.
        const std::string c = "/Users/u/.gemini/antigravity-cli";
        const std::string id = "644fc7ed-74af-413b-ac5f-e7fa1f479c11";
        const std::vector<std::string> open = {
            c + "/log/cli-20261222_211807.log", c + "/conversation_summaries.db",
            c + "/conversation_summaries.db-wal", c + "/brain", c + "/conversations",
            c + "/conversations/" + id + ".db-shm", c + "/presence/" + id + ".lock",
            c + "/conversations/" + id + ".db", c + "/brain/" + id + "/.system_generated",
            "/Users/u/project/conversations/somebody-elses.db"};
        CHECK(conversationsInOpenFiles(open, c) == std::vector<std::string>{id});
        CHECK(conversationsInOpenFiles(open, c + "/") == std::vector<std::string>{id});
        // Another home's files are not this one's.
        CHECK(conversationsInOpenFiles(open, "/Users/u/.other/antigravity-cli").empty());
        // A subagent's brain folder beside it: both, in order.
        CHECK(conversationsInOpenFiles({c + "/brain/" + id, c + "/brain/5b1c0e2a-7d3f-4c1e"}, c) ==
              (std::vector<std::string>{id, "5b1c0e2a-7d3f-4c1e"}));
        // Not ids: too short, a dot, a lock that is not in presence.
        CHECK(conversationsInOpenFiles({c + "/brain/x", c + "/brain/../../etc", c + "/conversations/" + id + ".lock",
                                        c + "/presence/" + id + ".db"},
                                       c)
                  .empty());
        CHECK(conversationsInOpenFiles({c + "/conversations/" + id + ".db"}, "") ==
              std::vector<std::string>{id});
    }

    GROUP("agysessions:pinned");
    {
        // agy run in a terminal whose shell sat outside the window's folder
        // records that folder (the owner's: file:///); the conversation
        // running in the window's terminal is listed all the same.
        const char *const kOther = "0f9e8d7c-6b5a-4938-8271-605f4e3d2c1b";
        AgentIndex::Options opt;
        opt.catalog = catalogReader(cli);
        AgentIndex::Index index(fs, opt, AgentTranscript::antigravity());
        index.setFolder(folder);
        index.refresh();
        CHECK(index.rows().size() == 3);
        index.setPinned({kOther});
        CHECK(index.refresh());
        std::vector<AgentIndex::Index::Row> rows = index.rows();
        CHECK(rows.size() == 4);
        bool found = false;
        for (const AgentIndex::Index::Row &r : rows)
            if (r.session->sessionId == kOther) {
                found = true;
                CHECK(r.depth == 0 && r.session->cwd == other && r.session->description == "Fix the build.");
            }
        CHECK(found);
        // With no folder (a window on / or the home folder): only it.
        AgentIndex::Index none(fs, opt, AgentTranscript::antigravity());
        none.setFolder("");
        CHECK(!none.refresh());
        none.setPinned({kOther});
        CHECK(none.refresh());
        rows = none.rows();
        CHECK(rows.size() == 1 && rows[0].session->sessionId == kOther);
        // Unpinned: gone.
        none.setPinned({});
        none.refresh();
        CHECK(none.rows().empty());
    }

    GROUP("agysessions:evidence");
    {
        AgentEvidence::Evidence ev = AgentEvidence::read(fs, editT);
        using AgentEvidence::EntryKind;
        std::vector<EntryKind> kinds;
        for (const auto &e : ev.entries) kinds.push_back(e.kind);
        CHECK(kinds == (std::vector<EntryKind>{EntryKind::Prompt, EntryKind::Tool, EntryKind::Edit,
                                               EntryKind::Command}));
        if (ev.entries.size() == 4) {
            CHECK(ev.entries[0].text ==
                  "Change a.py to print hello instead of hi, then run python3 a.py to check it.");
            CHECK(ev.entries[1].tool == "Read" && ev.entries[1].path == folder + "/a.py" &&
                  ev.entries[1].answered && !ev.entries[1].isError);
        }
        CHECK(ev.edits.size() == 1 && ev.commands.size() == 1);
        if (ev.edits.size() == 1) {
            CHECK(ev.edits[0].tool == "Edit" && ev.edits[0].path == folder + "/a.py");
            CHECK(ev.edits[0].answered && !ev.edits[0].isError);
        }
        if (ev.commands.size() == 1) {
            const AgentEvidence::Command &c = ev.commands[0];
            CHECK(c.command == "python3 a.py" && c.description == "Run a.py");
            CHECK(c.answered && c.isError);
            AgentTranscript::Output o = AgentTranscript::readOutput(fs, editT, c.output);
            bool denied = false;
            for (const std::string &line : o.head) denied |= line.find("user denied permission") != std::string::npos;
            CHECK(denied);
        }
        CHECK(ev.finalMessage.empty() && ev.badLines == 0);
        // The read session's answer is a message; the step added above
        // is its final one now.
        AgentEvidence::Evidence rd = AgentEvidence::read(fs, readT);
        CHECK(rd.entries.size() == 4);
        if (rd.entries.size() == 4) {
            CHECK(rd.entries[1].kind == EntryKind::Tool && rd.entries[2].kind == EntryKind::Message);
            CHECK(rd.entries[2].text.find("prints:") != std::string::npos);
        }
        CHECK(rd.finalMessage == "It prints hi.");
        // A subagent's task is its prompt.
        AgentEvidence::Evidence sb = AgentEvidence::read(fs, subT);
        CHECK(!sb.entries.empty() && sb.entries[0].kind == EntryKind::Prompt &&
              sb.entries[0].text == "List the Python files.");
        CHECK(sb.entries.size() == 3 && sb.entries[1].tool == "Glob" &&
              sb.entries[1].text == "*.py in " + folder);
    }

    GROUP("agysessions:edits");
    {
        AgentEdits::FileHistory h = AgentEdits::collect(fs, editT, folder + "/a.py");
        CHECK(h.changes.size() == 1 && h.unreadable == 0);
        if (h.changes.size() == 1) {
            const AgentEdits::Change &c = h.changes[0];
            CHECK(c.tool == AgentEdits::Tool::Edit && c.oldText == "print(\"hi\")" &&
                  c.newText == "print(\"hello\")" && c.answered && !c.refused);
            CHECK(c.prompt.find("Change a.py to print hello") == 0);
        }
        AgentEdits::Result r = AgentEdits::analyze(h.changes, "print(\"hello\")\n", true);
        CHECK(r.rebuilt && r.before == "print(\"hi\")\n" && r.standing == 1);
        // The docs' other spellings, in either encoding (not yet seen).
        auto one = [](AgentEdits::Tool t, const std::string &in) {
            return AgentEdits::changesFromInput(t, in);
        };
        auto e1 = one(AgentEdits::Tool::Edit,
                      "{\"TargetContent\":\"a\",\"ReplacementContent\":\"b\",\"AllowMultiple\":\"true\"}");
        CHECK(e1.size() == 1 && e1[0].oldText == "a" && e1[0].newText == "b" && e1[0].replaceAll);
        auto m = one(AgentEdits::Tool::MultiEdit,
                     "{\"ReplacementChunks\":\"[{\\\"TargetContent\\\":\\\"x\\\",\\\"ReplacementContent\\\":"
                     "\\\"y\\\"},{\\\"TargetContent\\\":\\\"p\\\",\\\"ReplacementContent\\\":\\\"q\\\"}]\"}");
        CHECK(m.size() == 2 && m[1].oldText == "p" && m[1].parts == 2);
        auto w = one(AgentEdits::Tool::Write, "{\"TargetFile\":\"\\\"/p/n.py\\\"\",\"CodeContent\":\"\\\"x = 1\\\\n\\\"\"}");
        CHECK(w.size() == 1 && w[0].newText == "x = 1\n");
    }

    // A task's "starting" row goes once a session stands for it: by its
    // worktree, its folder, or (agy, whose workspace may be wider) its
    // first prompt, begun after the task.
    GROUP("agysessions:task");
    {
        using AgentView::taskMatches;
        const std::string wt = "/r/.claude/worktrees/fix-it";
        CHECK(taskMatches(wt, "Fix it", 1000, wt, "", "", 0));
        CHECK(taskMatches(wt, "Fix it", 1000, "", wt + "/src", "", 0));
        CHECK(taskMatches(wt, "Fix it", 1000, "", wt, "Something else", 2000));
        CHECK(!taskMatches(wt, "Fix it", 1000, "", "/r", "Something else", 2000));
        CHECK(taskMatches(wt, "Fix   it\n", 1000, "", "/r", "Fix it", 1001));
        CHECK(!taskMatches(wt, "Fix it", 1000, "", "/r", "Fix it", 500));   // an older session
        CHECK(!taskMatches(wt, "", 1000, "", "/r", "", 1001));
        CHECK(!taskMatches(wt + "x", "Fix it", 1000, "", wt + "/a", "Other", 1001));
        CHECK(AgentView::emptyText(true, true, "~/.gemini/antigravity-cli", "Antigravity") ==
              "No Antigravity transcripts: ~/.gemini/antigravity-cli does not exist. Sessions show "
              "here once Antigravity has worked in this folder.");
    }

    std::error_code ec;
    fsys::remove_all(root, ec);
}
