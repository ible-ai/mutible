#!/bin/bash
# codeberg-mirror.sh — publishes an ible repository's GitHub main on Codeberg,
# with its links pointing to Codeberg. The owner's rule (2026-12-02): what is
# on Codeberg points to Codeberg, what is on GitHub points to GitHub.
#
#   scripts/codeberg-mirror.sh mutible        (or graphible, adaptible,
#   scripts/codeberg-mirror.sh --dry-run ...   vizible)
#   scripts/codeberg-mirror.sh ible.ai ible-ai.github.io
#                                   a Codeberg name that differs from GitHub's
#
# GitHub's ible-ai/NAME (or GITHUB-NAME) is cloned (gh, signed in: GitHub hides ible-ai from
# everyone else since 2026-12-01), scripts/codeberg-links.py rewrites its
# main's links, and the result is pushed to codeberg.org/ible/NAME's main as
# one commit whose parents are Codeberg's main and GitHub's main. So
# Codeberg's main always fast-forwards, carries GitHub's history, and
# differs from GitHub's main only by that commit's link changes. GitHub's
# tags are pushed as they are (they keep GitHub's links). Run again when
# nothing changed, it pushes nothing.
#
# It refuses when Codeberg's main has a commit that is neither GitHub's nor
# one of its own: someone committed on Codeberg, and that would be lost.
# scripts/codeberg-publish.sh runs it for mutible on every release.
set -eu
dry=0
[ "${1:-}" = --dry-run ] && { dry=1; shift; }
NAME="${1:?usage: scripts/codeberg-mirror.sh [--dry-run] NAME [GITHUB-NAME]}"
GH_NAME="${2:-$NAME}"
HERE="$(cd "$(dirname "$0")" && pwd)"
CB="${MUTIBLE_CODEBERG_OWNER_URL:-git@codeberg.org:ible}/$NAME.git"
MARK="Codeberg: links point to Codeberg"

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
w="$TMP/$NAME"
gh repo clone "ible-ai/$GH_NAME" "$w" -- -q --filter=blob:none --no-checkout
cd "$w"
gh_main="$(git rev-parse origin/HEAD)"
branch="$(git symbolic-ref --short refs/remotes/origin/HEAD)"; branch="${branch#origin/}"
cb_main=""
if git fetch -q --filter=blob:none "$CB" "+refs/heads/$branch:refs/remotes/codeberg/$branch" 2>/dev/null; then
    cb_main="$(git rev-parse "codeberg/$branch")"
    # Codeberg's own commits must all be this script's.
    while read -r c; do
        [ -n "$c" ] || continue
        subject="$(git log -1 --format=%s "$c")"
        case "$subject" in
        "$MARK"*) ;;
        *) echo "error: codeberg.org/ible/$NAME has $c (\"$subject\"), which is not on GitHub" >&2
           echo "       nor made by this script; move it to GitHub first" >&2
           exit 1 ;;
        esac
    done < <(git rev-list "$gh_main..$cb_main")
fi

git checkout -q --detach "$gh_main"
echo "==> $NAME: GitHub's $branch ${gh_main:0:8}, Codeberg's ${cb_main:0:8}"
python3 -I "$HERE/codeberg-links.py" .
git add -A
tree="$(git write-tree)"

if [ -n "$cb_main" ] && [ "$(git rev-parse "$cb_main^{tree}")" = "$tree" ]; then
    echo "    Codeberg already has this; nothing to push"
    new="$cb_main"
else
    parents=()
    [ -n "$cb_main" ] && parents+=(-p "$cb_main")
    if [ -z "$cb_main" ] || ! git merge-base --is-ancestor "$gh_main" "$cb_main"; then
        [ "$gh_main" != "$cb_main" ] && parents+=(-p "$gh_main")
    fi
    new="$(git -c user.name="$(git -C "$HERE" config user.name)" \
                -c user.email="$(git -C "$HERE" config user.email)" \
           commit-tree "$tree" "${parents[@]}" \
           -m "$MARK (GitHub's ${gh_main:0:8})" \
           -m "Made by scripts/codeberg-mirror.sh in ible-ai/mutible: GitHub's $branch with its github.com/ible-ai links pointed at codeberg.org/ible (mutible's downloads at mut.ible.ai). GitHub keeps its own links.")"
    echo "    commit ${new:0:8} on ${cb_main:0:8}"
fi

if [ "$dry" = 1 ]; then
    git --no-pager diff --stat "$gh_main" "$new" | tail -1
    echo "    (dry run: nothing pushed)"
    exit 0
fi
[ "$new" = "$cb_main" ] || git push -q "$CB" "$new:refs/heads/$branch"
git push -q "$CB" --tags 2>&1 | grep -v '^Everything up-to-date' || true
echo "==> codeberg.org/ible/$NAME: $branch at ${new:0:8}"
