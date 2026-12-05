#!/usr/bin/env python3
"""Puts a release's Mutible.zip on https://mut.ible.ai, the download the
Codeberg tap's cask points to while GitHub hides ible-ai (since 2026-12-01).

    python3 -I scripts/site-release.py VERSION ZIP OUT-DIR
    python3 -I scripts/site-release.py --copy OUT-DIR [HOST]
        the copy alone, to edit and deploy; HOST is another of the ible
        sites (graph.ible.ai, adapt.ible.ai, viz.ible.ai, ible.ai), which
        are Cloudflare Pages projects deployed the same way

mut.ible.ai is the Cloudflare Pages project "mutible", deployed by hand
(wrangler pages deploy), and a deploy replaces the whole site. Its files
are not in this repository, so this script copies the site as it is
served: every page and file on mut.ible.ai that a page or stylesheet
links to, starting at / (an unknown path answers the home page with 200,
so a copy of the home page under another path is dropped). Then it

- undoes Cloudflare's email obfuscation, which rewrote what looked like an
  address (getty@tty1.service on /linux/desktop/) as it served the page;
  deploying the rewritten page would leave "[email protected]" there,
- puts ZIP at releases/download/vVERSION/Mutible.zip,
- lists it first on /releases/, above the older zips. Every zip stays
  listed: the copy holds only what a page links to, so an unlisted zip
  would be gone after the next deploy, and a cask pinned to it with it.

scripts/codeberg-publish.sh runs it and deploys OUT-DIR. Standard library
only.
"""

import os
import re
import shutil
import sys
import urllib.parse
import urllib.request

BASE = "https://mut.ible.ai"
HOST = "mut.ible.ai"


def fetch(path):
    req = urllib.request.Request(BASE + urllib.parse.quote(path),
                                 headers={"User-Agent": "mutible-site-release"})
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read(), r.headers.get("content-type", "")


def links(text):
    refs = re.findall(r'(?:href|src)="([^"]+)"', text)
    refs += re.findall(r'content="((?:/|https?://)[^"]+)"', text)
    refs += re.findall(r'url\(["\']?([^)"\']+)', text)
    for s in re.findall(r'srcset="([^"]+)"', text):
        refs += [x.strip().split()[0] for x in s.split(",") if x.strip()]
    return refs


def mirror(out):
    home = None
    seen, queue = set(), ["/"]
    while queue:
        path = queue.pop(0)
        if path in seen or path.startswith("/cdn-cgi/"):
            continue
        seen.add(path)
        try:
            body, ctype = fetch(path)
        except Exception as e:  # a dead link on the site is not ours to fix
            print(f"  skipped {path}: {e}")
            continue
        if path == "/":
            home = body
        elif ctype.startswith("text/html") and body == home:
            continue  # the not-found answer
        local = path + "index.html" if path.endswith("/") else path
        dest = os.path.join(out, local.lstrip("/"))
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "wb") as f:
            f.write(body)
        if ctype.startswith(("text/html", "text/css")):
            for ref in links(body.decode("utf-8", "replace")):
                u = urllib.parse.urlparse(urllib.parse.urljoin(BASE + path, ref))
                if u.netloc == HOST:
                    p = urllib.parse.unquote(u.path) or "/"
                    if p not in seen:
                        queue.append(p)


def undo_email_obfuscation(out):
    def decode(m):
        raw = bytes.fromhex(m.group(1))
        return bytes(b ^ raw[0] for b in raw[1:]).decode()

    for folder, _, names in os.walk(out):
        for name in names:
            if not name.endswith(".html"):
                continue
            p = os.path.join(folder, name)
            s = open(p, encoding="utf-8").read()
            t = re.sub(r'<a href="/cdn-cgi/l/email-protection[^"]*" class="__cf_email__" '
                       r'data-cfemail="([0-9a-f]+)">\[email&#160;protected\]</a>', decode, s)
            t = re.sub(r'<span class="__cf_email__" data-cfemail="([0-9a-f]+)">'
                       r'\[email&#160;protected\]</span>', decode, t)
            t = re.sub(r'<script data-cfasync="false" src="/cdn-cgi/[^"]*"></script>', "", t)
            if t != s:
                open(p, "w", encoding="utf-8").write(t)
            if "cdn-cgi" in t or "__cf_email__" in t:
                sys.exit(f"error: {p} still has Cloudflare's rewriting in it")


def main():
    global BASE, HOST
    if len(sys.argv) in (3, 4) and sys.argv[1] == "--copy":
        out = sys.argv[2]
        if len(sys.argv) == 4:
            HOST = sys.argv[3]
            BASE = "https://" + HOST
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        print(f"==> Copying {BASE} as served")
        mirror(out)
        undo_email_obfuscation(out)
        print(f"==> {out}: {sum(len(f) for _, _, f in os.walk(out))} files")
        return
    if len(sys.argv) != 4:
        sys.exit(__doc__.split("\n\n")[1])
    version, zip_path, out = sys.argv[1].lstrip("v"), sys.argv[2], sys.argv[3]
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    print(f"==> Copying {BASE} as served")
    mirror(out)
    undo_email_obfuscation(out)
    dest = os.path.join(out, f"releases/download/v{version}/Mutible.zip")
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    shutil.copyfile(zip_path, dest)
    page = os.path.join(out, "releases/index.html")
    s = open(page, encoding="utf-8").read()
    mb = os.path.getsize(zip_path) / 1048576
    line = (f'<li><a href="/releases/download/v{version}/Mutible.zip">Mutible.zip</a> '
            f'(v{version}, {mb:.1f} MB)</li>')
    first = re.search(r'<li><a href="/releases/download/v[^/]+/Mutible\.zip">', s)
    if f'/releases/download/v{version}/Mutible.zip"' in s:
        pass
    elif not first:
        sys.exit("error: /releases/ lists no Mutible.zip to put the new version above")
    else:
        s = s[:first.start()] + line + "\n" + s[first.start():]
        open(page, "w", encoding="utf-8").write(s)
    count = sum(len(f) for _, _, f in os.walk(out))
    print(f"==> {out}: {count} files, v{version}'s zip added")


if __name__ == "__main__":
    main()
