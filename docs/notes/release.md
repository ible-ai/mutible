# Releases, the PPA and distribution

Area notes moved out of `CLAUDE.md` (see its "Area notes" list). The text
below is as it stood there; section names quoted in it ("see ...") are
found through that list.

## Releases for Linux and the PPA

(Moved from CLAUDE.md's "Build, test, run, release".)

- `scripts/release.sh --linux 1.2.1`: a Linux-only release, which runs on the
  ThinkPad too: tests, stamps `Info.plist` (the Linux version comes from it),
  pushes `main` with the tag, uploads to the PPA. No GitHub Release, zip, APK
  or cask, so Homebrew and Obtainium stay on the last full release. Ubuntu
  users get Linux changes only through a release of one kind or the other.
- `scripts/ppa.sh VERSION [N]` builds the Ubuntu source package (`debian/`,
  versions like `1.6.0-1~ppa1~resolute1`) in an ubuntu:26.04 container, signs
  it on the Mac with the gpg key named in `~/.config/mutible/ppa-key-id` (the
  old `~/.config/minicode/ppa-key-id` is read while that is missing), and
  uploads it to `ppa:echansen/minicode` (`--dry-run` and `--simulate` send
  nothing). From 1.6.0 the source package is `mutible`, building `mutible`
  and `minicode`, a transitional package that moves PPA users over (the PPA <!-- rename-mutible: keep -->
  keeps its name; `packaging/PPA.md`, "What the packages hold"). Setup is in `packaging/PPA.md`. Account `echansen`, key
  340F7652...1F40 in the Mac's gpg with its passphrase in the Keychain;
  Launchpad builds amd64 about 35 minutes after an upload, and ppa.sh (so
  release.sh too) waits for it (`scripts/ppa-wait.sh VERSION [N]`, the PPA's
  public getBuildRecords) and fails unless it is "Successfully built" (exit 3
  failed: upload N+1; 4 not seen to end: run ppa-wait.sh again; `--no-wait`
  or `MINICODE_PPA_NO_WAIT=1` skips it; `ppa:wait` tests it on canned
  answers). 1.5.13's build failed unseen when the scripts stopped at dput.
  Every Launchpad API query sends `Cache-Control: no-cache`: on 2026-11-18
  Launchpad's squid cache kept getBuildRecords' answer for one URL eight
  hours old, and the wait for 1.6.1 gave up while the build was uploading. The ThinkPad has its
  own key (AEE321CE...DB7F9335) and no Docker, so there ppa.sh runs the
  packaging tools directly (`packaging/PPA.md`, step 9). On the Mac it needs
  Docker, which must not be started unattended (see "Verification").

## Distribution

- **From 2026-12-01 to 12-11 GitHub hid ible-ai** from anyone not signed
  in (the "owner marked spammy" flag; `docs/ci.md`): the repo, every
  release's zip and the GitHub tap answered 404. The flag was lifted on
  2026-12-11; on 2026-12-22 the repo, a release's zip, the raw tap and the
  API all answered 200 signed out. Codeberg and mut.ible.ai ("The website"
  below), set up for those days, stay as a mirror: `release.sh` still ends
  with `scripts/codeberg-publish.sh X`. If the flag comes back, the
  owner's own copy is upgraded by `gh release download vX -R
  ible-ai/mutible -p Mutible.zip`, its sha256 checked against the cask,
  moved to `$(brew --cache --cask ible-ai/tap/mutible)`, then `brew
  upgrade --cask ible-ai/tap/mutible`.

- `ible-ai/mutible` (public; hidden 2026-12-01 to 12-11, above); each `vX.Y.Z` GitHub Release carries the zip
  and the signed APK.
- `ible-ai/homebrew-tap` holds only `Casks/mutible.rb`, written by
  `release.sh` from `packaging/mutible.rb` (the only copy anyone edits). The
  cask clears the quarantine flag in `postflight_steps` (Homebrew 7 deprecated
  `postflight`; `{{appdir}}` is the token); check edits with `brew style` in
  `/opt/homebrew/Library/Taps/ible-ai/homebrew-tap`. Homebrew is the only
  updater, so the cask must not declare `auto_updates` (a plain `brew upgrade`
  would skip it). Homebrew runs `lsregister` only when it reopens apps it quit;
  macOS registers a new bundle in /Applications itself.
- The rename (1.6.0): the app was minicode, in `e-c-hansen/minicode` with <!-- rename-mutible: keep -->
  the cask `e-c-hansen/tap/minicode`. That cask stays in the old tap as <!-- rename-mutible: keep -->
  `packaging/minicode.rb`, deprecated (`deprecate!` with <!-- rename-mutible: keep -->
  `replacement_cask: "ible-ai/tap/mutible"`, and caveats saying how to
  move), never stamped again; `release.sh` writes it into the old tap when
  it differs. The new cask links `mutible`, `mbl` and `minicode`, so it <!-- rename-mutible: keep -->
  `conflicts_with` the old one, which links `minicode` too. The cask's <!-- rename-mutible: keep -->
  `desc` is "Your machine, in plain sight" (brew style refuses a full stop).
  The Android APK keeps its name and key, and the PPA its name, through
  the rename. Both casks load with
  `brew ruby -e 'Cask::CaskLoader::FromPathLoader.new(Pathname(ARGV[0])).load(config: nil)' <file>`
  (`brew info` refuses a path).
- **Until 2026-11-29** (since then: "The website" below, by hand on
  Cloudflare) the homepage, https://mut.ible.ai (2026-11-18), was the README:
  `.github/workflows/pages.yml` renders it with GitHub's Markdown API
  (`gh api markdown -F text=@README.md`, which keeps the page as
  github.com shows it) and `site/build.py` puts it in `site/template.html`
  with `site/site.css`, copies `docs/demos` and `docs/brand` beside it (so
  the README's relative pictures work as they are), sends every other
  relative link to its page on github.com, gives the headings GitHub's ids
  (the API's output has none, so `#get-started` would go nowhere), and
  writes `CNAME`. It deploys on a push to main that touches the README,
  the demos, the brand, `site/` or the workflow; a pull request touching
  them only builds. Not Jekyll over the repository: that would publish
  every Markdown file, and some hold Liquid-like `{{`. To see a change
  without a push, run the workflow's two commands into a scratch folder.
  The domain and HTTPS are set in the repository's Pages settings, not
  here; the DNS is ible.ai's. Until the domain is set the site is at
  https://ible.ai/mutible/ (the org's own site holds ible.ai, so
  ible-ai.github.io/mutible/ redirects there); every path in the template
  is relative so both work. A later page (the browser version's landing
  page) is a template of its own beside this one.
- Not notarized (that needs the paid Apple Developer Program);
  `scripts/sign-and-notarize.sh` is ready.
- The APK is signed with `~/.config/minicode/release.keystore` (password in the
  Keychain, `minicode-android-keystore`); every update must carry that
  signature, so never regenerate it (the user keeps a backup). Installed by
  hand or through Obtainium.
- Ubuntu PPA `ppa:echansen/minicode` (a lost key can be replaced on Launchpad).
  Traps: macOS `tar` adds `._*` files `dpkg-source` rejects (`git archive`);
  `tar` fails with ENOSYS under Docker Desktop's amd64 emulation; gpg-agent
  cannot be forwarded into Docker Desktop, so signing is on the host.

### The website, mut.ible.ai, and the Codeberg mirror

- **What serves what.** mut.ible.ai is the Cloudflare Pages project
  **`mutible`** (account `CF_ACCOUNT_ID`, production branch `main`, no git
  connection: every deploy is a direct upload with wrangler; also
  `mutible.pages.dev`). It holds the homepage, `/releases/` (the downloads
  page), `/releases/download/vX/Mutible.zip`, `/linux/`, `/linux/desktop/`,
  `/android/`, `/docs/REFERENCE.html`, `/BUILD-LINUX.html`, `/ROADMAP.html`,
  the demo GIFs and the brand pictures. It was made by hand on 2026-11-29
  from the README, with every link sent to Codeberg instead of GitHub; its
  files are **not in this repository**. `site/build.py` and
  `.github/workflows/pages.yml` built the GitHub Pages version before that
  and no longer deploy anything. Codeberg's user `ible` holds
  `ible/mutible` (main and every tag; not a pull mirror, pushed to) and
  `ible/homebrew-tap`, whose `Casks/mutible.rb` is `packaging/mutible.rb`
  with its url on mut.ible.ai. The website tells people to
  `brew tap ible-ai/tap https://codeberg.org/ible/homebrew-tap.git`.
- **Codeberg links to Codeberg, GitHub to GitHub** (the owner's rule,
  2026-12-02). GitHub's repositories keep their GitHub links. Codeberg's
  copies (`ible/mutible`, `graphible`, `adaptible`, `vizible`, and `ible.ai`,
  which is `ible-ai.github.io` on GitHub) are published by
  `scripts/codeberg-mirror.sh NAME [GITHUB-NAME]`: GitHub's main with its
  links rewritten by `scripts/codeberg-links.py` (`github.com/ible-ai/X`
  to `codeberg.org/ible/X`, `/blob/main/` to `/src/branch/main/`,
  mutible's releases to mut.ible.ai, "on GitHub" beside them to "on
  Codeberg"), pushed as one commit whose parents are Codeberg's main and
  GitHub's main, so Codeberg's main fast-forwards and differs from
  GitHub's only by the links. In mutible that includes the app's own clone
  URL (`kRepository`) and its tests, which pass rewritten. Never push
  GitHub's main to Codeberg directly, and never commit on Codeberg: the
  script refuses to run over a commit that is not GitHub's or its own.
  Tags are GitHub's, links and all. `codeberg-publish.sh` runs it for
  mutible; the other four only when someone runs it after a change on
  GitHub. The ible.ai page's link icons are still GitHub's logo.
- **The other ible sites** are Cloudflare Pages projects of the same
  account, deployed the same way (direct upload, production branch
  `main`): `graphible` (graph.ible.ai), `adaptible` (adapt.ible.ai),
  `vizible` (viz.ible.ai, `vizible-aw5.pages.dev`) and `ible-ai` (ible.ai,
  www.ible.ai). `npx wrangler@4 pages project list`, with the token below,
  lists them. `site-release.py --copy <dir> graph.ible.ai` copies one.
- **A release** (`scripts/codeberg-publish.sh X`, run by `release.sh`;
  safe to run again): mirrors main and the tags to Codeberg over SSH
  (`codeberg-mirror.sh mutible`) (this Mac's
  key is Codeberg's user `ible`); if mut.ible.ai does not already serve
  vX's zip, downloads it from the GitHub release with `gh`, checks it
  against the cask, builds the site with `scripts/site-release.py X <zip>
  <dir>` and deploys it; then bumps version and sha256 in the Codeberg tap,
  only once mut.ible.ai serves the zip with the cask's checksum (else it
  exits 3 and says what is missing). The Codeberg tap is never ahead of its
  download.
- **Any other change to the site** (wording, a page, a link):
  `python3 -I scripts/site-release.py --copy <dir>` copies the site exactly
  as served (checked: wrangler then finds every file already uploaded),
  edit the files there, and deploy:
  `CLOUDFLARE_API_TOKEN="$CF_TOKEN" CLOUDFLARE_ACCOUNT_ID="$CF_ACCOUNT_ID" npx --yes wrangler@4 pages deploy <dir> --project-name mutible --branch main --commit-dirty=true`.
  Run it from a folder that is not a git checkout, or pass `--branch main`
  as here, or the deploy goes to a preview branch. Each deploy prints its
  own `https://<id>.mutible.pages.dev`; look there before trusting
  mut.ible.ai's cache. To undo one: `wrangler pages deployment list
  --project-name mutible`, then roll back to the previous id in the
  Cloudflare dashboard (Pages, mutible, Deployments).
- **Traps** (2026-12-02):
  - The shell has three Cloudflare variables. **`CF_TOKEN` with
    `CF_ACCOUNT_ID`** can deploy Pages; `CLOUDFLARE_API_TOKEN`, which
    wrangler reads by itself, answers "Authentication error [code: 10000]"
    for Pages, so pass `CF_TOKEN` as `CLOUDFLARE_API_TOKEN` on the command.
    No `wrangler login` is needed. `.wrangler/cache/pages.json` in the
    checkout names the project `graphible` (graph.ible.ai), left by another
    deploy: ignore it.
  - A deploy **replaces the whole site**: a file left out of the folder is
    gone. The copy holds only what a page or stylesheet links to, so every
    zip stays listed on `/releases/` (site-release.py adds the new one on
    top and keeps the rest).
  - A path the site lacks answers **the home page with 200**, not 404:
    check a download by its checksum or content type, never by status.
  - Cloudflare's **email obfuscation** rewrites anything that looks like an
    address as it serves a page (`getty@tty1.service` on `/linux/desktop/`
    came back as `[email protected]` with a `/cdn-cgi/` script). A copy taken
    by `curl` has the rewriting in it; site-release.py undoes it, and
    stops if any is left.

## Traps

Each trap's first sentence, in the order it appears above; the whole
text is in place in its section.

- PPA: Every Launchpad API query sends `Cache-Control: no-cache`.
- Distribution: Traps: macOS `tar` adds `._*` files `dpkg-source` rejects (`git archive`);
