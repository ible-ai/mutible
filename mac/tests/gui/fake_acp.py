#!/usr/bin/env python3
"""fake_acp.py: a stand-in ACP agent for the `acp` GUI suite (AcpSuite.mm).

Replays a recorded `agy acp` session (tests/fixtures/antigravity/acp/*.jsonl,
one {"t", "dir", "msg"} a line) on stdio: for each line the probe sent
("c2a") it reads one line from stdin and logs it; for each line agy sent
("a2c") it writes it, with the answer's id changed to the id the client
actually used for that request. Then it waits for stdin to close and exits 0.

    fake_acp.py <fixture> <log> [--big N]

--big N first writes a session/update N bytes long (a session_info_update
for the session "big"), to check the framing across many reads.
Everything received goes to <log>, one JSON object a line; a line that is
not the method the recording expects is logged with "mismatch".
"""
import json
import sys


def main():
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
