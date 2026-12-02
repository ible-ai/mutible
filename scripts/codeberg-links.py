#!/usr/bin/env python3
"""Rewrites a checkout's links to GitHub into links to Codeberg, for the
copy of an ible repository that is published on Codeberg.

    python3 -I scripts/codeberg-links.py CHECKOUT

The owner's rule (2026-12-02): what is on Codeberg points to Codeberg, and
what is on GitHub points to GitHub. GitHub keeps every repository as it is;
scripts/codeberg-mirror.sh runs this on a checkout of GitHub's main and
publishes the result to Codeberg as one commit on top.

Every tracked text file is rewritten:

- github.com/ible-ai/NAME          -> codeberg.org/ible/NAME (with .git,
  git+https:// and no scheme alike); github.com/ible-ai -> codeberg.org/ible
- github.com/e-c-hansen/minicode    -> as ible-ai/mutible (its old name)
- .../blob/BRANCH/PATH, .../tree/BRANCH/PATH -> .../src/branch/BRANCH/PATH
- mutible's releases, which Codeberg does not have:
  .../releases/download/... -> https://mut.ible.ai/releases/download/...,
  any other .../releases page -> https://mut.ible.ai/releases/
- on a line where a link was rewritten, "on GitHub", ">GitHub <",
  "GitHub organization" and "github repo" say Codeberg.

Prints each file it changed, with a count. Standard library only.
"""

import os
import re
import subprocess
import sys

URL = re.compile(
    r'(?P<scheme>git\+https://|https?://)?github\.com/'
    r'(?P<owner>ible-ai|e-c-hansen/minicode)'
    r'(?:/(?P<repo>[A-Za-z0-9._-]+))?'
    r'(?P<rest>/[^\s"\'<>)\]`,]*)?'
)


def codeberg(m):
    scheme = m.group("scheme") or ""
    owner, repo, rest = m.group("owner"), m.group("repo"), m.group("rest") or ""
    if owner == "e-c-hansen/minicode":
        # The old repository: its "repo" group is really the path's first part.
        rest = ("/" + repo if repo else "") + rest
        repo = "mutible"
    if not repo:
        return f"{scheme}codeberg.org/ible{rest}"
    bare = repo[:-4] if repo.endswith(".git") else repo
    if bare == "mutible":
        d = re.match(r"/releases/download/(.*)", rest)
        if d:
            return f"https://mut.ible.ai/releases/download/{d.group(1)}"
        if re.match(r"/releases(/|$)", rest):
            return "https://mut.ible.ai/releases/"
    b = re.match(r"/(?:blob|tree)/([^/]+)(.*)", rest)
    if b:
        rest = f"/src/branch/{b.group(1)}{b.group(2)}"
    return f"{scheme}codeberg.org/ible/{repo}{rest}"


WORDS = [
    (re.compile(r"\bible-ai GitHub organization\b"), "ible organization on Codeberg"),
    (re.compile(r"\bGitHub organization\b"), "Codeberg organization"),
    (re.compile(r"\bon GitHub\b"), "on Codeberg"),
    (re.compile(r">GitHub <"), ">Codeberg <"),
    (re.compile(r"\bgithub repo\b"), "codeberg repo"),
]


def rewrite_line(line):
    new, n = URL.subn(codeberg, line)
    if n:
        for pat, rep in WORDS:
            new = pat.sub(rep, new)
    return new, n


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__.split("\n\n")[1])
    top = sys.argv[1]
    files = subprocess.run(["git", "-C", top, "ls-files", "-z"], check=True,
                           capture_output=True).stdout.split(b"\0")
    total = 0
    for f in files:
        if not f:
            continue
        path = os.path.join(top, os.fsdecode(f))
        if os.path.islink(path) or not os.path.isfile(path):
            continue
        raw = open(path, "rb").read()
        if b"\0" in raw or b"github.com/" not in raw:
            continue
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError:
            continue
        out, count = [], 0
        for line in text.splitlines(keepends=True):
            new, n = rewrite_line(line)
            out.append(new)
            count += n
        if count:
            open(path, "w", encoding="utf-8", newline="").write("".join(out))
            print(f"  {count:3} {os.fsdecode(f)}")
            total += count
    print(f"  {total} links now point to Codeberg")


if __name__ == "__main__":
    main()
