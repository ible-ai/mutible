// AntigravitySessions.cpp — see AntigravitySessions.h.
#include "AntigravitySessions.h"

#include "AgentTranscript.h"
#include "Json.h"
#include "SqliteRead.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdlib>
#include <sys/stat.h>

namespace AntigravitySessions {

namespace {

std::string join(const std::string &dir, const std::string &name) {
    if (dir.empty()) return name;
    return dir.back() == '/' ? dir + name : dir + "/" + name;
}

std::string upper(std::string s) {
    for (char &c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

int hexv(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool truthy(const std::string &v) {
    const std::string u = upper(v);
    return u == "1" || u == "TRUE";
}

}  // namespace

std::string cliDir(const std::string &antigravityHome) {
    std::string h = antigravityHome;
    while (h.size() > 1 && h.back() == '/') h.pop_back();
    return h + "/antigravity-cli";
}

std::string databasePath(const std::string &dir) { return join(dir, "conversation_summaries.db"); }

std::string brainDir(const std::string &dir) { return join(dir, "brain"); }

std::string transcriptPath(const std::string &brain, const std::string &id) {
    if (id.empty() || id == "." || id == ".." || id.find('/') != std::string::npos ||
        id.find('\0') != std::string::npos)
        return "";
    return join(join(brain, id), ".system_generated/logs/transcript.jsonl");
}

std::vector<std::string> conversationsInOpenFiles(const std::vector<std::string> &paths,
                                                  const std::string &cliDir) {
    std::vector<std::string> out;
    std::string root = cliDir;
    while (root.size() > 1 && root.back() == '/') root.pop_back();
    auto idLike = [](const std::string &id) {
        if (id.size() < 8 || id.size() > 128) return false;
        for (char c : id)
            if (!std::isalnum((unsigned char)c) && c != '-' && c != '_') return false;
        return true;
    };
    auto add = [&](const std::string &id) {
        if (idLike(id) && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    };
    for (const std::string &p : paths) {
        std::string rest;
        if (root.empty()) {
            rest = p;
        } else {
            if (p.size() <= root.size() + 1 || p.compare(0, root.size(), root) != 0 ||
                p[root.size()] != '/')
                continue;
            rest = p.substr(root.size());   // "/conversations/<id>.db", ...
        }
        for (const char *dir : {"/conversations/", "/presence/", "/brain/"}) {
            const std::string d = dir;
            size_t at = root.empty() ? rest.rfind(d) : (rest.compare(0, d.size(), d) == 0 ? 0 : std::string::npos);
            if (at == std::string::npos) continue;
            std::string name = rest.substr(at + d.size());
            if (d == "/brain/") {
                add(name.substr(0, name.find('/')));
            } else if (name.find('/') == std::string::npos) {
                for (const char *ext : {".db-wal", ".db-shm", ".db", ".lock"}) {
                    const std::string e = ext;
                    if (name.size() > e.size() && name.compare(name.size() - e.size(), e.size(), e) == 0 &&
                        (d == "/presence/") == (e == ".lock")) {
                        add(name.substr(0, name.size() - e.size()));
                        break;
                    }
                }
            }
            break;
        }
    }
    return out;
}

std::string pathFromFileUri(const std::string &uri) {
    static const std::string kScheme = "file://";
    if (uri.size() <= kScheme.size()) return "";
    for (size_t i = 0; i < kScheme.size(); i++)
        if (std::tolower((unsigned char)uri[i]) != kScheme[i]) return "";
    size_t p = kScheme.size();
    // file://localhost/x is /x; any other host is not this Mac's.
    if (uri[p] != '/') {
        static const std::string kLocal = "localhost/";
        if (uri.compare(p, kLocal.size(), kLocal) != 0) return "";
        p += kLocal.size() - 1;
    }
    std::string out;
    for (size_t i = p; i < uri.size(); i++) {
        const char c = uri[i];
        if (c == '?' || c == '#') break;
        if (c == '%' && i + 2 < uri.size() && hexv(uri[i + 1]) >= 0 && hexv(uri[i + 2]) >= 0) {
            const char d = (char)(hexv(uri[i + 1]) * 16 + hexv(uri[i + 2]));
            if (d == '\0') return "";
            out += d;
            i += 2;
        } else {
            out += c;
        }
    }
    while (out.size() > 1 && out.back() == '/') out.pop_back();
    return out;
}

std::vector<std::string> workspacePaths(const std::string &urisJson) {
    std::vector<std::string> out;
    auto add = [&](const std::string &v) {
        std::string p = v.compare(0, 1, "/") == 0 ? v : pathFromFileUri(v);
        while (p.size() > 1 && p.back() == '/') p.pop_back();
        if (!p.empty() && p[0] == '/' && std::find(out.begin(), out.end(), p) == out.end())
            out.push_back(p);
    };
    Json j;
    if (Json::parse(urisJson, j)) {
        if (j.isArray()) {
            for (const Json &v : j.elements())
                if (v.isString()) add(v.asString());
                else if (v.isObject()) add(v["uri"].asString());
        } else if (j.isString()) {
            add(j.asString());
        }
        return out;
    }
    // Cut short, or not JSON: the whole quoted strings in it.
    size_t i = 0;
    while ((i = urisJson.find('"', i)) != std::string::npos) {
        std::string s;
        size_t k = i + 1;
        bool closed = false;
        for (; k < urisJson.size(); k++) {
            if (urisJson[k] == '\\' && k + 1 < urisJson.size()) { s += urisJson[++k]; continue; }
            if (urisJson[k] == '"') { closed = true; break; }
            s += urisJson[k];
        }
        if (!closed) break;
        add(s);
        i = k + 1;
    }
    if (out.empty() && !urisJson.empty() && urisJson[0] != '[' && urisJson[0] != '"') add(urisJson);
    return out;
}

bool finished(const Summary &s) {
    if (s.killed) return true;
    const std::string st = upper(s.status);
    if (st.find("IDLE") != std::string::npos) return !s.notFullyIdle;
    for (const char *w : {"DONE", "COMPLETE", "CANCEL", "ERROR", "FAIL", "KILLED"})
        if (st.find(w) != std::string::npos) return true;
    return false;
}

bool isInlineRun(const Summary &s) {
    static const std::string kPreamble = "You are the inline agent of mutible";
    size_t i = 0;
    while (i < s.preview.size() && std::isspace((unsigned char)s.preview[i])) i++;
    return s.preview.compare(i, kPreamble.size(), kPreamble) == 0;
}

std::vector<Summary> fromPage(const std::vector<std::string> &columns,
                              const std::vector<std::vector<std::string>> &rows) {
    auto col = [&](const char *name) -> int {
        for (size_t i = 0; i < columns.size(); i++)
            if (columns[i] == name) return (int)i;
        return -1;
    };
    const int cId = col("conversation_id"), cTitle = col("title"), cPreview = col("preview"),
              cSteps = col("step_count"), cModified = col("last_modified_time"),
              cUris = col("workspace_uris"), cStatus = col("status"),
              cParent = col("parent_conversation_id"), cKilled = col("killed"),
              cNotIdle = col("not_fully_idle"), cInput = col("last_user_input_time");
    std::vector<Summary> out;
    if (cId < 0) return out;
    for (const std::vector<std::string> &r : rows) {
        auto at = [&](int c) -> std::string {
            return c >= 0 && (size_t)c < r.size() ? r[(size_t)c] : std::string();
        };
        Summary s;
        s.id = at(cId);
        if (s.id.empty()) continue;
        s.title = at(cTitle);
        s.preview = at(cPreview);
        s.status = at(cStatus);
        s.parentId = at(cParent);
        s.workspaces = workspacePaths(at(cUris));
        s.steps = std::atoi(at(cSteps).c_str());
        s.lastModified = AgentTranscript::parseTime(at(cModified));
        s.lastUserInput = AgentTranscript::parseTime(at(cInput));
        s.killed = truthy(at(cKilled));
        s.notFullyIdle = truthy(at(cNotIdle));
        out.push_back(std::move(s));
    }
    return out;
}

bool read(const std::string &path, std::vector<Summary> *out, std::string *why, size_t limit) {
    out->clear();
    struct stat st;
    if (::stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        if (why) *why = "there is no conversation list";
        return false;
    }
    // SqliteRead opens with SQLITE_OPEN_NOFOLLOW, which refuses a path
    // through any symlink (/tmp, a home folder linked elsewhere): the
    // path resolved first.
    char real[PATH_MAX];
    const std::string resolved = ::realpath(path.c_str(), real) ? std::string(real) : path;
    SqliteRead::Database db;
    if (!db.open(resolved, why)) return false;
    SqliteRead::Page page;
    if (!db.rows("conversation_summaries", 0, limit, &page, why)) return false;
    std::vector<std::vector<std::string>> rows;
    rows.reserve(page.rows.size());
    for (const std::vector<SqliteRead::Cell> &r : page.rows) {
        std::vector<std::string> row;
        row.reserve(r.size());
        for (const SqliteRead::Cell &c : r) row.push_back(c.text);
        rows.push_back(std::move(row));
    }
    *out = fromPage(page.columns, rows);
    return true;
}

std::vector<AgentIndex::CatalogEntry> catalog(const std::vector<Summary> &summaries,
                                              const std::string &brain) {
    std::vector<AgentIndex::CatalogEntry> out;
    for (const Summary &s : summaries) {
        if (isInlineRun(s)) continue;
        AgentIndex::CatalogEntry c;
        c.transcript = transcriptPath(brain, s.id);
        if (c.transcript.empty()) continue;
        c.sessionId = s.id;
        c.parentId = s.parentId == s.id ? "" : s.parentId;
        c.folders = s.workspaces;
        c.title = s.title;
        c.preview = s.preview;
        c.lastActivity = std::max(s.lastModified, s.lastUserInput);
        c.started = 0;   // the transcript's first step says
        c.finished = finished(s);
        out.push_back(std::move(c));
    }
    return out;
}

std::function<std::vector<AgentIndex::CatalogEntry>()> catalogReader(const std::string &dir) {
    const std::string db = databasePath(dir), brain = brainDir(dir);
    return [db, brain]() {
        std::vector<Summary> rows;
        if (!read(db, &rows, nullptr)) return std::vector<AgentIndex::CatalogEntry>();
        return catalog(rows, brain);
    };
}

}  // namespace AntigravitySessions
