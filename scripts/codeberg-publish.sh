#!/bin/bash
# codeberg-publish.sh — puts a release on the Codeberg mirror, the route that
# works while GitHub hides ible-ai from anyone not signed in (since
# 2026-12-01, the "owner marked spammy" flag: the repo, its releases and the
# tap all answer 404). The website (mut.ible.ai) tells people to
#   brew tap ible-ai/tap https://codeberg.org/ible/homebrew-tap.git
# whose cask downloads https://mut.ible.ai/releases/download/vX/Mutible.zip,
# served by Cloudflare, not GitHub.
#
#   scripts/codeberg-publish.sh 1.6.29
#
# 1. publishes GitHub's main on codeberg.org/ible/mutible with its links
#    pointing to Codeberg (scripts/codeberg-mirror.sh), and the tags, vX
#    among them (SSH, the key Codeberg knows as the user ible);
# 2. puts vX's zip on mut.ible.ai, unless it is there already: downloads it
#    from the GitHub release (gh, signed in), checks its checksum, copies the
#    site as served and adds the zip (scripts/site-release.py), and deploys
#    that to the Cloudflare Pages project "mutible" with wrangler, as
#    CF_TOKEN with CF_ACCOUNT_ID (CLOUDFLARE_API_TOKEN, also set here, is a
#    token without Pages); then checks mut.ible.ai serves vX's zip with the
#    checksum in the tag's packaging/mutible.rb;
# 3. only then bumps version and sha256 in codeberg.org/ible/homebrew-tap's
#    Casks/mutible.rb (its url, mut.ible.ai's, is kept). A tap ahead of the
#    zip would break every install, so with the zip missing it stops there,
#    says so, and exits 3: upload the zip, then run this again.
# scripts/release.sh runs it last; it is safe to run again.
set -eu
VERSION="${1:?usage: scripts/codeberg-publish.sh VERSION}"
VERSION="${VERSION#v}"
REPO="$(cd "$(dirname "$0")/.." && pwd)"
CB_APP="${MUTIBLE_CODEBERG_APP:-git@codeberg.org:ible/mutible.git}"
CB_TAP="${MUTIBLE_CODEBERG_TAP:-git@codeberg.org:ible/homebrew-tap.git}"
ZIP_URL="https://mut.ible.ai/releases/download/v$VERSION/Mutible.zip"
cd "$REPO"

git fetch -q origin main "refs/tags/v$VERSION:refs/tags/v$VERSION"
"$REPO/scripts/codeberg-mirror.sh" mutible
git ls-remote --exit-code "$CB_APP" "refs/tags/v$VERSION" >/dev/null ||
    { echo "error: Codeberg has no tag v$VERSION after the mirror" >&2; exit 1; }

sha="$(git show "v$VERSION:packaging/mutible.rb" | sed -n 's/^ *sha256 "\([0-9a-f]*\)".*/\1/p')"
[ -n "$sha" ] || { echo "error: no sha256 in v$VERSION's packaging/mutible.rb" >&2; exit 1; }

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
served() { curl -sfL "$ZIP_URL" | shasum -a 256 | cut -d' ' -f1; }
got="$(served)"
if [ "$got" != "$sha" ]; then
    if [ -z "${CF_TOKEN:-}" ] || [ -z "${CF_ACCOUNT_ID:-}" ]; then
        echo "warning: CF_TOKEN and CF_ACCOUNT_ID are not set: not uploading to mut.ible.ai" >&2
    else
        echo "==> Putting v$VERSION's zip on mut.ible.ai"
        gh release download "v$VERSION" -R ible-ai/mutible -p Mutible.zip -D "$TMP"
        [ "$(shasum -a 256 "$TMP/Mutible.zip" | cut -d' ' -f1)" = "$sha" ] ||
            { echo "error: the GitHub release's zip is not the cask's" >&2; exit 1; }
        python3 -I scripts/site-release.py "$VERSION" "$TMP/Mutible.zip" "$TMP/site"
        (cd "$TMP" && CLOUDFLARE_API_TOKEN="$CF_TOKEN" CLOUDFLARE_ACCOUNT_ID="$CF_ACCOUNT_ID" \
            npx --yes wrangler@4 pages deploy site --project-name mutible --branch main \
            --commit-hash "$(git -C "$REPO" rev-parse --short "v$VERSION^{}")" \
            --commit-message "Release $VERSION" --commit-dirty=true) 2>&1 |
            grep -viE 'token' | tail -3
        for _ in 1 2 3 4 5 6; do got="$(served)"; [ "$got" = "$sha" ] && break; sleep 10; done
    fi
fi
echo "==> Checking $ZIP_URL"
if [ "$got" != "$sha" ]; then
    echo "The zip at $ZIP_URL is missing (the site answers its home page) or" >&2
    echo "is not v$VERSION's (sha256 $got, want $sha), so the Codeberg tap stays" >&2
    echo "where it is. Put the release's Mutible.zip there (set CF_TOKEN and" >&2
    echo "CF_ACCOUNT_ID, or upload it by hand), then run" >&2
    echo "  scripts/codeberg-publish.sh $VERSION" >&2
    exit 3
fi

echo "==> Writing $VERSION to the Codeberg tap"
git clone -q "$CB_TAP" "$TMP/tap"
cask="$TMP/tap/Casks/mutible.rb"
sed -i '' -e "s/^\( *version \)\"[^\"]*\"/\1\"$VERSION\"/" \
          -e "s/^\( *sha256 \)\"[0-9a-f]*\"/\1\"$sha\"/" "$cask"
grep -q "version \"$VERSION\"" "$cask" && grep -q "sha256 \"$sha\"" "$cask" ||
    { echo "error: could not set version and sha256 in the Codeberg cask" >&2; exit 1; }
git -C "$TMP/tap" add -A
if git -C "$TMP/tap" diff --cached --quiet; then
    echo "    (already $VERSION)"
else
    git -C "$TMP/tap" commit -q -m "Mutible $VERSION"
    git -C "$TMP/tap" push -q
fi
echo "==> Codeberg has $VERSION: brew upgrade --cask ible-ai/tap/mutible (tapped from Codeberg) pulls it."
