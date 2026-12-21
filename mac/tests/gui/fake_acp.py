#!/usr/bin/env python3
"""fake_acp.py: a stand-in ACP agent for the `acp` GUI suite (AcpSuite.mm).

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
the shapes agy 1.6.1 sent: initialize, then session/new (refused with ACP's
auth_required -32000 under --auth-fails), then for each prompt by its words:
  "stream": a chunk "Hello", then, once <dir>/go exists (the suite has seen
            the first chunk), a read tool call that completes, the rest of
            the message and end_turn;
  "hang":   a chunk "Working on it", then nothing until session/cancel,
            answered stopReason "cancelled";
  anything else: a chunk "Done." and end_turn.
It writes its pid to <dir>/pid, logs what it gets to <dir>/live.jsonl, and
exits when its stdin closes (or on SIGTERM, as any process does).
"""
import json
import os
import sys
import time


def live(folder, auth_fails):
    with open(os.path.join(folder, "pid"), "w") as f:
        f.write(str(os.getpid()))
    log = open(os.path.join(folder, "live.jsonl"), "a", encoding="utf-8")
    go = os.path.join(folder, "go")
    out = sys.stdout
    sid = "live-1"

    def send(msg):
        msg = dict(msg)
        msg["jsonrpc"] = "2.0"
        out.write(json.dumps(msg) + "\n")
        out.flush()

    def update(u):
        send({"method": "session/update", "params": {"sessionId": sid, "update": u}})

    def chunk(text):
        update({"sessionUpdate": "agent_message_chunk", "messageId": "step-3",
                "content": {"type": "text", "text": text}})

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
        if method == "initialize":
            send({"id": mid, "result": {
                "protocolVersion": 1,
                "agentCapabilities": {"loadSession": True,
                                      "promptCapabilities": {"embeddedContext": True}},
                "agentInfo": {"name": "Stand-in ACP Server", "version": "0.1"},
                "authMethods": [{"id": "oauth-personal", "name": "Log in with Google"}]}})
        elif method == "session/new":
            if auth_fails:
                send({"id": mid, "error": {"code": -32000, "message": "Authentication required"}})
            else:
                send({"id": mid, "result": {"sessionId": sid}})
        elif method == "session/prompt":
            text = " ".join(b.get("text", "") for b in msg["params"]["prompt"])
            if "stream" in text:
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
            elif "hang" in text:
                chunk("Working on it")
                hanging = mid
            else:
                chunk("Done.")
                send({"id": mid, "result": {"stopReason": "end_turn"}})
        elif method == "session/cancel":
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
