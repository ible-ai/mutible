#!/usr/bin/env python3
"""fake_acp.py: a stand-in ACP agent for the `acp` GUI suites, the Mac's
(mac/tests/gui/AcpSuite.mm) and the GTK port's (linux/tests/gui/AcpSuite.cpp).

Replays a recorded `agy acp` session (tests/fixtures/antigravity/acp/*.jsonl,
one {"t", "dir", "msg"} a line) on stdio: for each line the probe sent
("c2a") it reads one line from stdin and logs it; for each line agy sent
("a2c") it writes it, with the answer's id changed to the id the client
actually used for that request. Then it waits for stdin to close and exits 0.

    fake_acp.py <fixture> <log> [--big N]
    fake_acp.py --live <dir> [--auth-fails]

--big N first writes a session/update N bytes long (a session_info_update
for the session "big"), to check the framing across many reads.
Everything received goes to <log>, one JSON object a line; a line that is
not the method the recording expects is logged with "mismatch".

--live answers as an agent would, for the conversation pane's checks, in
the shapes agy 1.6.1 sent: initialize, then a session (refused with ACP's
auth_required -32000 under --auth-fails), then for each prompt by its words:
  "stream": a chunk "Hello", then, once <dir>/go exists (the suite has seen
            the first chunk), a read tool call that completes, the rest of
            the message and end_turn;
  "hang":   a chunk "Working on it", then nothing until session/cancel,
            answered stopReason "cancelled";
  "ask":    the permission requests in <dir>/ask.json, all at once: a list
            of {"toolCall": {...}, "options": [...]} (agy's Allow and Deny
            when not given). One allowed is carried out as agy does: its
            diff is written to the file (the old text replaced where it
            first is, or the whole new content), then "completed"; one
            denied is "failed". When all are answered the turn ends, with a
            chunk "Allowed." only if every one was allowed: agy ends a
            denied turn with no words. session/cancel ends it "cancelled";
  anything else: a chunk "Done." and end_turn.
Whatever its words, a prompt that finds <dir>/play.json takes that file away
and plays its steps in order, then end_turn. Each step is
  {"update": {...}}          a session/update;
  {"say": "...", "id": "x"}  a chunk of message x ("m1" when not given),
                             {"think": ...} the same of a thought;
  {"many": n, "say": ...}    n messages, "%d" in each its count;
  {"ask": toolCall}          a permission request, its answer not awaited;
  {"usage": {...}}           the tokens the turn's end reports;
  {"wait": "name"}           until <dir>/name exists.
<dir>/caps.json, when there, is its promptCapabilities (embeddedContext alone
when not), and <dir>/commands.json the availableCommands it says once its
session is made.

Its sessions are "live-1", "live-2" and on, each kept with what was said in
it in <dir>/sessions.json, so another process of it can go back to one:
session/load replays it as agy does (the prompts, the messages and finished
calls, then the answer) and session/resume does not; one not in the file is
refused. session/list answers a folder's, those that had a prompt.
<dir>/setup.json, when there, is {"modes": ..., "configOptions": ...}, what
a session's answer offers besides its id; session/set_mode answers {} and
says the mode after it (agy's order), a session gone back to is in its
default mode again, and session/set_config_option answers the whole list.
<dir>/sessioncaps.json, when there, is its sessionCapabilities (agy's list,
load and resume when not).
<dir>/refuse.json, {"method": "message"}, has requests refused, and while
<dir>/hold exists, holding a method's name, that method is not answered.

It writes its pid to <dir>/pid, the names of the MUTIBLE_* variables it was
given to <dir>/env.txt, logs what it gets to <dir>/live.jsonl, and
exits when its stdin closes (or on SIGTERM, as any process does).
"""
import json
import os
import sys
import time


def live(folder, auth_fails):
    with open(os.path.join(folder, "pid"), "w") as f:
        f.write(str(os.getpid()))
    with open(os.path.join(folder, "env.txt"), "w") as f:
        f.write(" ".join(sorted(k for k in os.environ if k.startswith("MUTIBLE_"))))
    log = open(os.path.join(folder, "live.jsonl"), "a", encoding="utf-8")
    go = os.path.join(folder, "go")
    out = sys.stdout
    sid = ""
    store = os.path.join(folder, "sessions.json")
    default_mode = mode = ""

    def told(name, other):
        path = os.path.join(folder, name)
        if not os.path.exists(path):
            return other
        with open(path, encoding="utf-8") as f:
            return json.load(f)

    def sessions():
        return told("sessions.json", {})

    def keep(change):
        """The session as the file has it, changed."""
        all_of = sessions()
        s = all_of.setdefault(sid, {"cwd": "", "title": "", "history": []})
        change(s)
        s["updatedAt"] = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
        with open(store + ".new", "w", encoding="utf-8") as f:
            json.dump(all_of, f)
        os.replace(store + ".new", store)

    def setup():
        """What a session's answer offers, in the mode it is in."""
        r = {"sessionId": sid}
        r.update(told("setup.json", {}))
        if "modes" in r:
            r["modes"]["currentModeId"] = mode or r["modes"]["currentModeId"]
        for o in r.get("configOptions", []):
            if o["id"] in chosen:
                o["currentValue"] = chosen[o["id"]]
            if o["id"] == "mode" and mode:
                o["currentValue"] = mode
        return r

    chosen = {}      # option id -> the value set

    def send(msg):
        msg = dict(msg)
        msg["jsonrpc"] = "2.0"
        out.write(json.dumps(msg) + "\n")
        out.flush()

    def update(u):
        if u["sessionUpdate"] in ("agent_message_chunk", "tool_call"):
            keep(lambda s: s["history"].append(u))
        if u["sessionUpdate"] == "session_info_update":
            keep(lambda s: s.update(title=u.get("title", "")))
        send({"method": "session/update", "params": {"sessionId": sid, "update": u}})

    def chunk(text):
        update({"sessionUpdate": "agent_message_chunk", "messageId": "step-3",
                "content": {"type": "text", "text": text}})

    def carry_out(call):
        for c in call.get("content", []):
            if c.get("type") != "diff":
                continue
            text = c["newText"]
            if "oldText" in c:
                with open(c["path"], encoding="utf-8") as f:
                    text = f.read().replace(c["oldText"], c["newText"], 1)
            with open(c["path"], "w", encoding="utf-8") as f:
                f.write(text)

    def play(steps):
        nonlocal asks
        result = {"stopReason": "end_turn"}
        for s in steps:
            kind = "agent_thought_chunk" if "think" in s else "agent_message_chunk"
            if "update" in s:
                update(s["update"])
            elif "ask" in s:
                asks += 1
                send({"id": str(asks), "method": "session/request_permission", "params": {
                    "sessionId": sid, "toolCall": s["ask"], "options": [
                        {"optionId": "allow", "name": "Allow", "kind": "allow_once"},
                        {"optionId": "deny", "name": "Deny", "kind": "reject_once"}]}})
            elif "usage" in s:
                result["usage"] = s["usage"]
            elif "wait" in s:
                for _ in range(3000):
                    if os.path.exists(os.path.join(folder, s["wait"])):
                        break
                    time.sleep(0.01)
            else:
                text = s.get("say", s.get("think"))
                for i in range(s.get("many", 1)):
                    update({"sessionUpdate": kind,
                            "messageId": "%s%s" % (s.get("id", "m1"), "-%d" % i if "many" in s else ""),
                            "content": {"type": "text",
                                        "text": text.replace("%d", str(i)) if "many" in s else text}})
        return result

    asked = {}       # request id -> its tool call, waiting for an answer
    asks = 0
    asking = None    # the id of the prompt that asked, and whether any was denied
    denied = False
    hanging = None   # the id of a prompt waiting for session/cancel
    sys.stderr.write("stand-in agent ready\n")
    sys.stderr.flush()
    for line in sys.stdin:
        try:
            msg = json.loads(line)
        except ValueError:
            continue
        log.write(json.dumps(msg) + "\n")
        log.flush()
        method = msg.get("method")
        mid = msg.get("id")
        hold = os.path.join(folder, "hold")
        for _ in range(3000):
            if not os.path.exists(hold) or open(hold).read().strip() != method:
                break
            time.sleep(0.01)
        refused = told("refuse.json", {})
        if method in refused:
            send({"id": mid, "error": {"code": -32603, "message": refused[method]}})
            continue
        if method == "initialize":
            send({"id": mid, "result": {
                "protocolVersion": 1,
                "agentCapabilities": {"loadSession": True,
                                      "promptCapabilities": told("caps.json", {"embeddedContext": True}),
                                      "sessionCapabilities": told("sessioncaps.json", {
                                          "list": {}, "load": {}, "resume": {}})},
                "agentInfo": {"name": "Stand-in ACP Server", "version": "0.1"},
                "authMethods": [{"id": "oauth-personal", "name": "Log in with Google"}]}})
        elif auth_fails:
            send({"id": mid, "error": {"code": -32000, "message": "Authentication required"}})
        elif method == "session/new":
            made = len(sessions()) + 1
            sid, mode, chosen = "live-%d" % made, default_mode, {}
            keep(lambda s: s.update(cwd=msg["params"]["cwd"]))
            send({"id": mid, "result": setup()})
            commands = told("commands.json", [])
            if commands:
                update({"sessionUpdate": "available_commands_update", "availableCommands": commands})
        elif method in ("session/load", "session/resume"):
            wanted = msg["params"]["sessionId"]
            if wanted not in sessions():
                send({"id": mid, "error": {"code": -32603, "message": "session not found"}})
                continue
            sid, mode, chosen = wanted, default_mode, {}
            if method == "session/load":
                for u in sessions()[sid]["history"]:
                    send({"method": "session/update", "params": {"sessionId": sid, "update": u}})
            send({"id": mid, "result": setup()})
        elif method == "session/list":
            cwd = msg["params"].get("cwd")
            send({"id": mid, "result": {"sessions": [
                {"sessionId": k, "cwd": s["cwd"], "title": s["title"], "updatedAt": s["updatedAt"]}
                for k, s in sessions().items() if s["history"] and cwd in (None, s["cwd"])]}})
        elif method == "session/set_mode":
            mode = msg["params"]["modeId"]
            send({"id": mid, "result": {}})
            update({"sessionUpdate": "current_mode_update", "currentModeId": mode})
            update({"sessionUpdate": "config_option_update", "configOptions": setup().get("configOptions", [])})
        elif method == "session/set_config_option":
            chosen[msg["params"]["configId"]] = msg["params"]["value"]
            send({"id": mid, "result": {"configOptions": setup().get("configOptions", [])}})
        elif method == "session/prompt":
            sid = msg["params"]["sessionId"]
            keep(lambda s: s["history"].append({"sessionUpdate": "user_message_chunk", "content": {
                "type": "text", "text": " ".join(b["text"] for b in msg["params"]["prompt"]
                                                 if b["type"] == "text")}}))
            text = " ".join(b["text"] for b in msg["params"]["prompt"] if b["type"] == "text")
            script = os.path.join(folder, "play.json")
            if os.path.exists(script):
                with open(script, encoding="utf-8") as f:
                    steps = json.load(f)
                os.unlink(script)
                send({"id": mid, "result": play(steps)})
            elif "stream" in text:
                update({"sessionUpdate": "session_info_update", "title": "Stand-in conversation"})
                chunk("Hello")
                for _ in range(1500):
                    if os.path.exists(go):
                        break
                    time.sleep(0.02)
                update({"sessionUpdate": "tool_call", "toolCallId": "call_1", "name": "read_file",
                        "title": "File a.py", "kind": "read", "status": "in_progress",
                        "rawInput": {"Path": "a.py"}})
                update({"sessionUpdate": "tool_call_update", "toolCallId": "call_1",
                        "status": "completed"})
                chunk(" from the stand-in.")
                send({"id": mid, "result": {"stopReason": "end_turn"}})
            elif text == "ask":
                with open(os.path.join(folder, "ask.json"), encoding="utf-8") as f:
                    wanted = json.load(f)
                asking, denied = mid, False
                for w in wanted:
                    asks += 1
                    call = dict(w["toolCall"], toolCallId="ask_%d" % asks, status="pending")
                    update(dict(call, sessionUpdate="tool_call"))
                    asked[str(asks)] = call
                    send({"id": str(asks), "method": "session/request_permission", "params": {
                        "sessionId": sid, "toolCall": call, "options": w.get("options", [
                            {"optionId": "allow", "name": "Allow", "kind": "allow_once"},
                            {"optionId": "deny", "name": "Deny", "kind": "reject_once"}])}})
            elif "hang" in text:
                chunk("Working on it")
                hanging = mid
            else:
                chunk("Done.")
                send({"id": mid, "result": {"stopReason": "end_turn"}})
        elif method is None and mid in asked:
            call = asked.pop(mid)
            option = msg.get("result", {}).get("outcome", {}).get("optionId", "")
            ok = option.startswith("allow")
            if ok:
                carry_out(call)
            denied = denied or not ok
            update({"sessionUpdate": "tool_call_update", "toolCallId": call["toolCallId"],
                    "status": "completed" if ok else "failed"})
            if not asked and asking is not None:
                if not denied:
                    chunk("Allowed.")
                send({"id": asking, "result": {"stopReason": "end_turn"}})
                asking = None
        elif method == "session/cancel":
            if asking is not None:
                send({"id": asking, "result": {"stopReason": "cancelled"}})
                asking = None
                asked.clear()
            if hanging is not None:
                send({"id": hanging, "result": {"stopReason": "cancelled"}})
                hanging = None
    log.write(json.dumps({"eof": True}) + "\n")


def main():
    if sys.argv[1] == "--live":
        live(sys.argv[2], "--auth-fails" in sys.argv[3:])
        return
    fixture, log_path = sys.argv[1], sys.argv[2]
    big = 0
    if len(sys.argv) > 4 and sys.argv[3] == "--big":
        big = int(sys.argv[4])
    rows = [json.loads(l) for l in open(fixture, encoding="utf-8") if l.strip()]
    log = open(log_path, "w", encoding="utf-8")
    out = sys.stdout
    sys.stderr.write("fake agent ready\n")
    sys.stderr.flush()
    if big:
        title = "x" * big
        msg = {"jsonrpc": "2.0", "method": "session/update",
               "params": {"sessionId": "big",
                          "update": {"sessionUpdate": "session_info_update", "title": title}}}
        out.write(json.dumps(msg) + "\n")
        out.flush()
    ids = {}   # the recording's request id -> the client's
    for row in rows:
        d, msg = row.get("dir"), row.get("msg")
        if d == "c2a":
            line = sys.stdin.readline()
            if not line:
                log.write(json.dumps({"eof": True}) + "\n")
                return
            try:
                got = json.loads(line)
            except ValueError:
                log.write(json.dumps({"mismatch": "not json", "line": line[:200]}) + "\n")
                continue
            entry = {"got": got}
            if msg.get("method") != got.get("method"):
                entry["mismatch"] = "expected %s" % msg.get("method")
            if "method" in msg and "id" in msg:
                ids[json.dumps(msg["id"])] = got.get("id")
            log.write(json.dumps(entry) + "\n")
            log.flush()
        elif d == "a2c":
            if "method" not in msg and "id" in msg:
                key = json.dumps(msg["id"])
                if key in ids:
                    msg = dict(msg)
                    msg["id"] = ids[key]
            out.write(json.dumps(msg) + "\n")
            out.flush()
    # Until the client closes our stdin.
    while sys.stdin.readline():
        pass
    log.write(json.dumps({"eof": True}) + "\n")


if __name__ == "__main__":
    main()
