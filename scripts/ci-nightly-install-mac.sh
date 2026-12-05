#!/bin/bash
# ci-nightly-install-mac.sh — has launchd run scripts/ci-nightly-mac.sh from
# this checkout every half hour from 00:00 to 05:30 (a try finds the Mac in
# use, or the night's run going, or the trees passed already, and does
# nothing), as a LaunchAgent of the logged-in user
# (the GUI checks need the user's window server session).
#
#   scripts/ci-nightly-install-mac.sh             install, or update it
#   scripts/ci-nightly-install-mac.sh --remove    stop and remove it
#
# A Mac asleep at midnight runs the job when it next wakes, which the script
# then skips as daytime. To have the Mac awake for it, once:
#   sudo pmset repeat wakeorpoweron MTWRFSU 23:58:00
set -eu
LABEL=ai.ible.mutible.nightly-checks
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
REPO="$(cd "$(dirname "$0")/.." && pwd)"
STATE="${MUTIBLE_NIGHTLY_DIR:-$HOME/.cache/mutible-nightly}"
domain="gui/$(id -u)"

launchctl bootout "$domain/$LABEL" 2>/dev/null || true
if [ "${1:-}" = --remove ]; then
    rm -f "$PLIST"
    echo "Removed $LABEL."
    exit 0
fi

mkdir -p "$HOME/Library/LaunchAgents" "$STATE"
# What launchd runs: main's newest copy of ci-nightly-mac.sh, whatever
# branch this checkout is on, or this checkout's copy while main has none.
cat >"$STATE/launch.sh" <<LAUNCH
#!/bin/bash
git -C "$REPO" fetch --quiet origin main 2>/dev/null
if git -C "$REPO" show origin/main:scripts/ci-nightly-mac.sh >"$STATE/ci-nightly-mac.sh" 2>/dev/null; then :
else cp "$REPO/scripts/ci-nightly-mac.sh" "$STATE/ci-nightly-mac.sh"; fi
MUTIBLE_REPO="$REPO" exec /bin/bash "$STATE/ci-nightly-mac.sh" "\$@"
LAUNCH
chmod +x "$STATE/launch.sh"
cat >"$PLIST" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>Label</key><string>$LABEL</string>
    <key>ProgramArguments</key>
    <array>
        <string>/bin/bash</string>
        <string>$STATE/launch.sh</string>
    </array>
    <key>StartCalendarInterval</key>
    <array>
$(for h in 0 1 2 3 4 5; do for m in 0 30; do
    echo "        <dict><key>Hour</key><integer>$h</integer><key>Minute</key><integer>$m</integer></dict>"
done; done)
    </array>
    <key>EnvironmentVariables</key>
    <dict>
        <key>PATH</key><string>/opt/homebrew/bin:/opt/homebrew/sbin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin</string>
        <key>LANG</key><string>en_US.UTF-8</string>
    </dict>
    <key>ProcessType</key><string>Standard</string>
    <key>LowPriorityIO</key><false/>
    <key>StandardOutPath</key><string>$STATE/launchd.log</string>
    <key>StandardErrorPath</key><string>$STATE/launchd.log</string>
</dict>
</plist>
EOF
plutil -lint "$PLIST" >/dev/null
launchctl bootstrap "$domain" "$PLIST"
echo "Installed $LABEL: main's scripts/ci-nightly-mac.sh, on $REPO's .git, every half hour, 00:00 to 05:30."
echo "Its log: $STATE/nightly.log; the last night's results: $STATE/runs/summary.txt"
