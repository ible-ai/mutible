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
# 1. pushes origin's main and the tag vX to codeberg.org/ible/mutible (SSH,
#    the key Codeberg knows as the user ible);
# 2. checks mut.ible.ai serves vX's zip with the checksum in the tag's
#    packaging/mutible.rb;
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
echo "==> Pushing main and v$VERSION to Codeberg"
git push -q "$CB_APP" origin/main:refs/heads/main "refs/tags/v$VERSION"

sha="$(git show "v$VERSION:packaging/mutible.rb" | sed -n 's/^ *sha256 "\([0-9a-f]*\)".*/\1/p')"
[ -n "$sha" ] || { echo "error: no sha256 in v$VERSION's packaging/mutible.rb" >&2; exit 1; }

echo "==> Checking $ZIP_URL"
got="$(curl -sfL "$ZIP_URL" | shasum -a 256 | cut -d' ' -f1)"
if [ "$got" != "$sha" ]; then
    echo "The zip at $ZIP_URL is missing (the site answers its home page) or" >&2
    echo "is not v$VERSION's (sha256 $got, want $sha), so the Codeberg tap stays" >&2
    echo "where it is. Upload the release's Mutible.zip there, then run" >&2
    echo "  scripts/codeberg-publish.sh $VERSION" >&2
    exit 3
fi

echo "==> Writing $VERSION to the Codeberg tap"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
git clone -q "$CB_TAP" "$TMP"
cask="$TMP/Casks/mutible.rb"
sed -i '' -e "s/^\( *version \)\"[^\"]*\"/\1\"$VERSION\"/" \
          -e "s/^\( *sha256 \)\"[0-9a-f]*\"/\1\"$sha\"/" "$cask"
grep -q "version \"$VERSION\"" "$cask" && grep -q "sha256 \"$sha\"" "$cask" ||
    { echo "error: could not set version and sha256 in the Codeberg cask" >&2; exit 1; }
git -C "$TMP" add -A
if git -C "$TMP" diff --cached --quiet; then
    echo "    (already $VERSION)"
else
    git -C "$TMP" commit -q -m "Mutible $VERSION"
    git -C "$TMP" push -q
fi
echo "==> Codeberg has $VERSION: brew upgrade --cask ible-ai/tap/mutible (tapped from Codeberg) pulls it."
